#include <stdarg.h>
#include <stdio.h>

#include "front/front.h"
#include "quad/kernels.h"

/* Builds a world from an IR, through the C API of quad/world.h (ADR 0011
 * section 3, step 4). Each call is made in the order of the IR, so two
 * equal IRs give two equal worlds. */

static QwStatus stop(QWorld *w, char **error, QwStatus s, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static QwStatus stop(QWorld *w, char **error, QwStatus s, const char *fmt, ...)
{
    if (error) {
        Buf b = { 0 };
        char msg[600];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(msg, sizeof msg, fmt, ap);
        va_end(ap);
        qf_buf_puts(&b, msg);
        *error = b.s;
    }
    qw_free(w);
    return s;
}

/* The world takes a name of letters, digits and '_'. A name of the IR, such
 * as %energy, shop.%coin or "closed" | "open", gets those characters. Then a
 * number makes it different from the names before it. */
static char *world_name(const char *name, char **taken, uint32_t ntaken)
{
    Buf b = { 0 };
    for (const char *p = name; *p; p++) {
        bool ok = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_';
        if (ok) qf_buf_putc(&b, *p);
        else if (b.len && b.s[b.len - 1] != '_') qf_buf_putc(&b, '_');
    }
    while (b.len && b.s[b.len - 1] == '_') b.s[--b.len] = 0;
    if (!b.len) qf_buf_puts(&b, "kind");
    size_t stem = b.len;
    for (unsigned k = 2;; k++) {
        bool free_ = true;
        for (uint32_t i = 0; i < ntaken; i++) free_ &= strcmp(taken[i], b.s) != 0;
        if (free_) return b.s;
        b.len = stem;
        b.s[stem] = 0;
        qf_buf_printf(&b, "_%u", k);
    }
}

/* The kernel native.rate for the transfers of a kernel use (ADR 0020): one
 * slot for each bind, with the quantity type of its cell. NULL without memory. */
static QkKernel *rate_kernel(const QIr *ir, const QiKernelUse *ku)
{
    QkSlot *slots = calloc(ku->nbinds ? ku->nbinds : 1, sizeof *slots);
    QkRateTransfer *moves = calloc(ku->ntransfers, sizeof *moves);
    /* the gains of the stocks (ADR 0025): each stock and each gain is a bind of the kernel use */
    QkRateGain *gains = calloc(ku->ngains ? ku->ngains : 1, sizeof *gains);
    bool *guarded = calloc(ku->ntransfers ? ku->ntransfers : 1, sizeof *guarded);
    QkKernel *k = NULL;
    if (slots && moves && gains && guarded) {
        for (uint32_t b = 0; b < ku->nbinds; b++) {
            const QiKind *kind = &ir->kinds[ir->cells[ku->binds[b].cell].kind];
            slots[b] = (QkSlot) { ku->binds[b].slot, ku->binds[b].role, kind->dimension, kind->scale, { Q_NINF, Q_INF } };
        }
        for (uint32_t t = 0; t < ku->ntransfers; t++) {
            const QiTransfer *tr = &ku->transfers[t];
            uint32_t ends[5] = { tr->rate, tr->tolerance, tr->from, tr->to, tr->ratio };
            uint32_t at[5] = { QK_NONE, QK_NONE, QK_NONE, QK_NONE, QK_NONE };
            for (int e = 0; e < 5; e++)
                for (uint32_t b = 0; b < ku->nbinds && ends[e] != QI_NONE; b++)
                    if (ku->binds[b].cell == ends[e]) at[e] = b;
            moves[t] = (QkRateTransfer) { tr->name, at[0], at[1], at[2], at[3], at[4] };
            guarded[t] = !tr->watched;
            /* the kernel reads the tolerance as a part of one, in units of 10^-9 */
            if (at[1] != QK_NONE) {
                slots[at[1]].scale = -9;
                slots[at[1]].valid = (QInterval) { 1, 1000000000 };
            }
        }
        /* The stocks of a loop get the numbers 0, 1, ... in the order in which a gain first names them */
        uint32_t *stock = calloc(2 * (size_t) ku->ngains + 1, sizeof *stock), *loop = calloc(2 * (size_t) ku->ngains + 1, sizeof *loop);
        uint32_t nstocks = 0;
        for (uint32_t r = 0; r < ku->ngains && stock && loop; r++) {
            const QiGain *gn = &ku->gains[r];
            static const uint32_t kinds[] = { [QI_GAIN_LOOP] = QK_GAIN_LOOP, [QI_GAIN_RATE] = QK_GAIN_RATE, [QI_GAIN_FLOW] = QK_GAIN_FLOW,
                                              [QI_GAIN_LEVEL] = QK_GAIN_LEVEL, [QI_GAIN_NET] = QK_GAIN_NET,
                                              [QI_GAIN_TOL] = QK_GAIN_TOL, [QI_GAIN_OWN] = QK_GAIN_OWN };
            gains[r] = (QkRateGain) { kinds[gn->kind], gn->loop == QI_NONE ? QK_NONE : gn->loop, QK_NONE, QK_NONE, QK_NONE,
                                      gn->transfer == QI_NONE ? QK_NONE : gn->transfer, gn->minus };
            for (int end = 0; end < 2 && gn->kind == QI_GAIN_LOOP; end++) {
                const uint32_t cell = end ? gn->column : gn->row;
                uint32_t n = 0, at = QK_NONE;
                for (uint32_t s = 0; s < nstocks; s++)
                    if (loop[s] == gn->loop) {
                        if (stock[s] == cell) at = n;
                        n++;
                    }
                if (at == QK_NONE) {
                    at = n;
                    stock[nstocks] = cell;
                    loop[nstocks++] = gn->loop;
                }
                if (end) gains[r].column = at;
                else gains[r].row = at;
            }
            /* the value of a stock and the net flow on it: the number of the stock in its loop, from a gain */
            if (gn->kind == QI_GAIN_LEVEL || gn->kind == QI_GAIN_NET || gn->kind == QI_GAIN_OWN)
                for (uint32_t s = 0, num = 0; s < nstocks; s++)
                    if (loop[s] == gn->loop) {
                        if (stock[s] == gn->row) gains[r].row = num;
                        num++;
                    }
            /* a gain is an IN slot. A rate can be a stock of the phenomenon: a speed is the rate of a position */
            for (uint32_t b = 0; b < ku->nbinds && gn->cell != QI_NONE; b++)
                if (ku->binds[b].cell == gn->cell &&
                    (ku->binds[b].role == QK_IN || (gn->kind != QI_GAIN_LOOP && gn->kind != QI_GAIN_FLOW && ku->binds[b].role == QK_STOCK)))
                    gains[r].slot = b;
        }
        if (stock && loop) k = qk_rate_new_gains(slots, ku->nbinds, moves, ku->ntransfers, gains, ku->ngains, guarded);
        free(stock);
        free(loop);
    }
    free(slots);
    free(moves);
    free(gains);
    free(guarded);
    return k;
}

static QnStatus add_prop(QNet *net, const QiProp *p, bool set, QnCell z, QnCell x, QnCell y, QStatus *q);

/* Adds the propagator of the IR to a network. set: cell[0] is a set cell.
 * guard: the cell of the condition of its `if` block (ADR 0031), or
 * QN_NO_GUARD. */
QnStatus qi_add_prop(QNet *net, const QiProp *p, bool set, QnCell z, QnCell x, QnCell y, QnCell guard, QStatus *q)
{
    QnStatus s = qn_set_guard(net, guard);
    if (s) return s;
    s = add_prop(net, p, set, z, x, y, q);
    qn_set_guard(net, QN_NO_GUARD);
    return s;
}

static QnStatus add_prop(QNet *net, const QiProp *p, bool set, QnCell z, QnCell x, QnCell y, QStatus *q)
{
    if (p->oneway) {
        /* it computes z only (ADR 0025): never a relation, and never a contradiction */
        switch (p->op) {
        case QI_EQUAL:      return set ? QN_EDOMAIN : qn_compute(net, QN_COPY, z, x, x, q);
        case QI_SUM:        return qn_compute(net, QN_ADD, z, x, y, q);
        case QI_DIFFERENCE: return qn_compute(net, QN_SUBTRACT, z, x, y, q);
        case QI_PRODUCT:    return qn_compute(net, QN_MULTIPLY, z, x, y, q);
        case QI_QUOTIENT:   return qn_compute(net, QN_DIVIDE, z, x, y, q);
        default:            return QN_EVALUE;
        }
    }
    switch (p->op) {
    case QI_EQUAL:      return set ? qn_set_equal(net, z, x) : qn_equal(net, z, x, q);
    case QI_SUM:        return qn_sum(net, z, x, y, q);
    case QI_DIFFERENCE: return qn_difference(net, z, x, y, q);
    case QI_PRODUCT:    return qn_product(net, z, x, y, q);
    case QI_QUOTIENT:   return qn_quotient(net, z, x, y, q);
    case QI_LESS_EQUAL: return qn_less_equal(net, z, x, false, q);
    case QI_LESS:       return qn_less_equal(net, z, x, true, q);
    case QI_MIN:        return qn_min(net, z, x, y, q);
    case QI_MAX:        return qn_max(net, z, x, y, q);
    case QI_IN_RANGE:   return qn_reify_in(net, z, x, p->range);
    case QI_IN_SET:     return qn_reify_set(net, z, x, p->mask);
    case QI_AND:        return qn_and(net, z, x, y);
    case QI_OR:         return qn_or(net, z, x, y);
    case QI_NOT:        return qn_not(net, z, x);
    }
    return QN_EVALUE;
}

QwStatus qi_instantiate(const QIr *ir, uint64_t seed, const QiOptions *opt, QWorld **out, char **error)
{
    return qi_instantiate_group(ir, seed, opt, false, out, error);
}

bool qi_has_blocks(const QIr *ir)
{
    for (uint32_t i = 0; i < ir->nprops; i++)
        if (ir->props[i].guard) return true;
    return false;
}

bool qi_needs_group(const QIr *ir)
{
    for (uint32_t i = 0; i < ir->nprops; i++)
        if (ir->props[i].guard || ir->props[i].op == QI_MIN || ir->props[i].op == QI_MAX) return true;
    return false;
}

QwStatus qi_instantiate_group(const QIr *ir, uint64_t seed, const QiOptions *opt, bool group, QWorld **out, char **error)
{
    *out = NULL;
    if (error) *error = NULL;
    /* A law of an `if` block changes a rate at a jump, and the smallest or the largest of two values changes
     * the slope of a rate at a point. The group step finds the time of each: it reads the laws over the path
     * of a step. The kernel native.rate sees a jump only after its step, and it has no gain for a function of
     * `math`. So content with a block or with such a function always has the group step (ADR 0031). */
    group = group || qi_needs_group(ir);
    QWorld *w = qw_new(seed, ir->tick_scale);
    if (!w) return stop(NULL, error, QW_ENOMEM, "no memory for a world");
    QwStatus s = QW_OK;
    uint32_t nnames = ir->nkinds + ir->nenums;
    char   **names = qf_xcalloc(nnames + 1, sizeof *names);
    QwKind  *kinds = qf_xcalloc(nnames + 1, sizeof *kinds);          /* the kinds, then the enumerations */
    QwPhen  *phens = qf_xcalloc(ir->nphens + 1, sizeof *phens);
    QnCell  *cells = qf_xcalloc(ir->ncells + 1, sizeof *cells);
    uint32_t taken = 0;
    char    *why = NULL;                                              /* a message that is not the world's */

    for (uint32_t i = 0; i < ir->nbases && !s; i++) s = qw_base_dim(w, ir->bases[i]);
    for (uint32_t i = 0; i < ir->nkinds && !s; i++) {
        const QiKind *k = &ir->kinds[i];
        if (k->rounding != Q_ROUND_HALF_EVEN) {
            Buf b = { 0 };
            qf_buf_printf(&b, "kind %s: the world rounds half to even, and it has no other rounding yet", k->name);
            why = b.s;
            s = QW_ETYPE;
            break;
        }
        if (k->floating) {
            s = qw_float_kind(w, k->dimension, &kinds[i]);       /* an inner value of 18 digits (ADR 0028) */
            continue;
        }
        if (k->anonymous) {
            s = qw_anonymous_kind(w, k->dimension, k->scale, &kinds[i]);
            continue;
        }
        names[taken] = world_name(k->name, names, taken);
        s = qw_kind(w, names[taken], k->dimension, k->scale, k->conserved, &kinds[i]);
        taken++;
    }
    for (uint32_t i = 0; i < ir->nenums && !s; i++) {
        const QiEnum *en = &ir->enums[i];
        if (!strcmp(en->name, "bool")) {                              /* the world's built-in kind: false, true */
            kinds[ir->nkinds + i] = qw_boolean(w);
            continue;
        }
        names[taken] = world_name(en->name, names, taken);
        s = qw_enum_kind(w, names[taken], (const char *const *) en->atoms, en->natoms, &kinds[ir->nkinds + i]);
        taken++;
    }
    for (uint32_t i = 0; i < ir->nphens && !s; i++) {
        const QiPhen *ph = &ir->phens[i];
        s = qw_phenomenon(w, ph->name, &phens[i]);
        if (!s) s = qw_set_type(w, phens[i], ph->type);
        /* the first model that the world gets is active: the model of the start, and then the others (ADR 0021) */
        if (!s && ph->nmodels) s = qw_model(w, phens[i], ph->models[ph->start]);
        for (uint32_t m = 0; m < ph->nmodels && !s; m++)
            if (m != ph->start) s = qw_model(w, phens[i], ph->models[m]);
    }
    for (uint32_t i = 0; i < ir->ncells && !s; i++) {
        const QiCell *c = &ir->cells[i];
        s = c->domain == QI_SET && c->derived ? qw_derived_set_cell(w, c->path, kinds[ir->nkinds + c->kind], c->mask, &cells[i])
            : c->domain == QI_SET ? qw_set_cell(w, c->path, kinds[ir->nkinds + c->kind], c->mask, &cells[i])
            : c->domain == QI_FLOAT && !ir->kinds[c->kind].floating ? qw_float_cell(w, c->path, kinds[c->kind], c->base, &cells[i])
            : c->derived        ? qw_derived_cell(w, c->path, kinds[c->kind], c->base, &cells[i])
                                : qw_cell(w, c->path, kinds[c->kind], c->base, &cells[i]);
    }
    for (uint32_t i = 0; i < ir->naliases && !s; i++)
        s = qw_alias(w, ir->aliases[i].path, ir->cells[ir->aliases[i].cell].path);
    /* The operations of kernels that compute laws (ADR 0029). With the kernels in use, the laws that an operation
     * computes get no propagator. With the check, each law runs, and the world compares each operation with it. */
    const bool laws_only = opt && opt->laws_only, check_ops = opt && opt->check_operations && !laws_only;
    for (uint32_t i = 0; i < ir->nprops && !s; i++) {
        const QiProp *p = &ir->props[i];
        if (p->cover && !laws_only && !check_ops) continue;
        QnCell z = cells[p->cell[0]], x = cells[p->cell[1]], y = p->cell[2] == QI_NONE ? 0 : cells[p->cell[2]];
        QNet *net = qw_net(w);
        QStatus q = Q_OK;
        /* a propagator of a model runs only while the model is active */
        if (p->model != QI_NONE && (s = qw_model_begin(w, phens[p->mphen], ir->phens[p->mphen].models[p->model]))) break;
        QnStatus n = qi_add_prop(net, p, ir->cells[p->cell[0]].domain == QI_SET, z, x, y,
                                 p->guard ? cells[p->guard - 1] : QN_NO_GUARD, &q);
        if (p->model != QI_NONE) qw_model_end(w);
        if (n == QN_OK && p->guard && (s = qw_block_condition(w, cells[p->guard - 1]))) break;
        if (n != QN_OK) {
            Buf b = { 0 };
            qf_buf_printf(&b, "the law %s: %s: %s%s%s", p->name, p->law, qn_status_str(n),
                          n == QN_ETYPE ? ": " : "", n == QN_ETYPE ? q_status_str(q) : "");
            why = b.s;
            s = n == QN_ENOMEM ? QW_ENOMEM : QW_ETYPE;
        }
    }
    /* one call of an operation for all the things that it computes: the rows of its table */
    for (uint32_t i = 0; i < ir->nops && !s && !laws_only; i++) {
        const QiOpUse *u = &ir->ops[i];
        if (u->why) continue;
        bool first = true;
        uint32_t nrows = 0;
        for (uint32_t j = 0; j < ir->nops; j++) {
            const QiOpUse *v = &ir->ops[j];
            if (v->why || v->op != u->op || strcmp(v->kernel, u->kernel)) continue;
            if (j < i) first = false;
            nrows++;
        }
        if (!first) continue;
        Buf name = { 0 };
        qf_buf_printf(&name, "%s.%s", u->kernel, u->operation);
        const QkKernel *k = NULL;
        uint32_t op = 0;
        if (!qi_find_operation(opt, name.s, &k, &op) || op != u->op || k->ops[op].nslots != u->nbinds) {
            Buf b = { 0 };
            qf_buf_printf(&b, "%s: unknown evaluator \"%s\": give qi_instantiate the kernels of qi_compile", ir->phens[u->phen].name,
                          name.s);
            why = b.s;
            s = QW_EKERNEL;
        }
        qf_buf_free(&name);
        if (s) break;
        QnCell *rows = qf_xcalloc((size_t) nrows * u->nbinds, sizeof *rows);
        uint32_t r = 0;
        for (uint32_t j = 0; j < ir->nops; j++) {
            const QiOpUse *v = &ir->ops[j];
            if (v->why || v->op != u->op || strcmp(v->kernel, u->kernel)) continue;
            for (uint32_t b = 0; b < v->nbinds; b++) rows[(size_t) r * u->nbinds + b] = cells[v->binds[b].cell];
            r++;
        }
        s = qw_operation(w, k, op, rows, nrows, check_ops);
        free(rows);
    }
    for (uint32_t i = 0; i < ir->nports && !s; i++) {
        const QiPort *pt = &ir->ports[i];
        if (pt->state == QI_PORT_CONNECTED) s = qw_connect(w, phens[pt->phen], pt->name, pt->target);
        for (uint32_t m = 0; pt->state == QI_PORT_MODEL && m < ir->phens[pt->phen].nmodels && !s; m++)
            s = qw_port(w, phens[pt->phen], pt->name, ir->phens[pt->phen].models[m], pt->targets[m]);
    }
    /* With the group (ADR 0009 section 9), the world steps each flow of native.rate, and no kernel native.rate
     * is attached */
    VEC(QwFlow) gflows = { 0 };
    VEC(QwFlowGain) ggains = { 0 };
    VEC(QwFloor) gfloors = { 0 };
    for (uint32_t i = 0; i < ir->nkernels && !s; i++) {
        const QiKernelUse *ku = &ir->kernels[i];
        const char *model = ku->model == QI_NONE ? NULL : ir->phens[ku->phen].models[ku->model];
        const QkKernel *k;
        if (group && ku->ntransfers && ku->transfers[0].rate != QI_NONE) {
            for (uint32_t t = 0; t < ku->ntransfers && !s; t++) {
                const QiTransfer *tr = &ku->transfers[t];
                const uint32_t flow = (uint32_t) gflows.n;
                /* A stock behind a port of the active model has a cell for each model. The group of the prototype
                 * has one cell for each stock, so such a flow is an error */
                for (uint32_t b = 0; b < ku->nbinds; b++) {
                    const QiBind *bd = &ku->binds[b];
                    if (bd->mcells && (bd->cell == tr->from || bd->cell == tr->to || bd->cell == tr->rate || bd->cell == tr->ratio)) {
                        Buf m = { 0 };
                        qf_buf_printf(&m, "%s: the flow %s goes through a port of the active model of %s, and the group of "
                                      "the prototype cannot follow a switch of the cell", ir->phens[ku->phen].name, tr->name,
                                      ir->phens[bd->mphen].name);
                        why = m.s;
                        s = QW_ENAME;
                        break;
                    }
                }
                if (s) break;
                /* the floor of a stock from the range of its field (ADR 0027 section 6) */
                const uint32_t ends[2] = { tr->from, tr->to };
                for (int e = 0; e < 2; e++) {
                    if (ends[e] == QI_NONE || ir->cells[ends[e]].range.lo == Q_NINF) continue;
                    bool have = false;
                    for (size_t g = 0; g < gfloors.n && !have; g++) have = gfloors.v[g].stock == cells[ends[e]];
                    QwFloor fl = { cells[ends[e]], ir->cells[ends[e]].range.lo };
                    if (!have) VEC_PUSH(gfloors, fl);
                }
                QwFlow f = { tr->from == QI_NONE ? QW_NO_CELL : cells[tr->from], tr->to == QI_NONE ? QW_NO_CELL : cells[tr->to],
                             cells[tr->rate], tr->ratio == QI_NONE ? QW_NO_CELL : cells[tr->ratio], cells[tr->tolerance],
                             phens[ku->phen], model, tr->exact };
                VEC_PUSH(gflows, f);
                for (uint32_t m = 0; tr->uses && m < 2 + tr->nmore; m++) {
                    const uint32_t cell = m < 2 ? tr->gain[m] : tr->more[m - 2];
                    const QiGainUse *u = &tr->uses[m];
                    if (cell == QI_NONE || u->row == QI_NONE || u->column == QI_NONE) continue;
                    QwFlowGain g = { flow, cells[u->column], cells[cell], u->row_size, u->column_size };
                    VEC_PUSH(ggains, g);
                }
            }
            continue;
        }
        if (ku->ntransfers && ku->transfers[0].rate != QI_NONE) {
            /* interactions with a rate: the kernel comes from the IR, and the world frees it */
            QkKernel *made = rate_kernel(ir, ku);
            s = made ? qw_adopt_kernel(w, made, qk_rate_free) : QW_ENOMEM;
            if (s && made) qk_rate_free(made);
            k = made;
        } else if (ku->size) {
            /* a kernel of a room with n cells: the same rule */
            QkKernel *made = qi_room_kernel(ku->kernel, ku->size);
            s = made ? qw_adopt_kernel(w, made, qk_free) : QW_ENOMEM;
            if (s && made) qk_free(made);
            k = made;
        } else if (!(k = qi_find_kernel(opt, ku->kernel))) {
            Buf b = { 0 };
            qf_buf_printf(&b, "%s: unknown evaluator \"%s\"", ir->phens[ku->phen].name, ku->kernel);
            why = b.s;
            s = QW_ENAME;
            break;
        }
        if (!s) s = model ? qw_model_attach(w, phens[ku->phen], model, k) : qw_attach(w, phens[ku->phen], k);
    }
    if (!s && group) s = qw_group(w, gflows.v, gflows.n, ggains.v, ggains.n, gfloors.v, gfloors.n);
    VEC_FREE(gflows);
    VEC_FREE(ggains);
    VEC_FREE(gfloors);
    for (uint32_t i = 0; i < ir->nmaps && !s; i++) {
        const QiMap *mp = &ir->maps[i];
        const QiPhen *ph = &ir->phens[mp->phen];
        const QkKernel *k = mp->size ? NULL : qi_find_kernel(opt, mp->kernel);
        if (mp->size) {
            QkKernel *made = qi_room_kernel(mp->kernel, mp->size);
            s = made ? qw_adopt_kernel(w, made, qk_free) : QW_ENOMEM;
            if (s && made) qk_free(made);
            if (s) break;
            k = made;
        }
        if (!k) {
            Buf b = { 0 };
            qf_buf_printf(&b, "the map %s.%s: unknown evaluator \"%s\"", ph->name, mp->name, mp->kernel);
            why = b.s;
            s = QW_ENAME;
            break;
        }
        s = qw_transition(w, phens[mp->phen], mp->name, ph->models[mp->from], ph->models[mp->to], k);
        if (!s && mp->when.path) {
            /* the condition of the content (ADR 0022) */
            QwCondition c = { mp->when.path, mp->when.range, mp->when.mask };
            s = qw_transition_when(w, phens[mp->phen], mp->name, &c);
        }
    }

    for (uint32_t i = 0; i < taken; i++) free(names[i]);
    free(names);
    free(kinds);
    free(phens);
    free(cells);
    if (s) {
        QwStatus r = stop(w, error, s, "%s", why ? why : qw_error(w));
        free(why);
        return r;
    }
    *out = w;
    return QW_OK;
}

QwStatus qi_switch(const QIr *ir, QWorld *w, const char *phen, const char *model)
{
    (void) ir;
    QwPhen p;
    QwStatus s = qw_find_phenomenon(w, phen, &p);
    return s ? s : qw_switch_to(w, p, model);
}
