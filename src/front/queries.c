#include "front/queries.h"
#include "observe/guard.h"
#include "quad/observe.h"
#include <stdio.h>

const char qi_query_prelude[] =
    "package quad\n"
    "#Observe: {path:text, mode:text, lifetime:text, kind:text, threshold:_}\n"
    "#Lifetime: {when:text}\n"
    "#Population: {lanes:%count, history:%count, edits:%count, proof:%count}\n"
    "#Register: {before:text, after:text, initial:bool}\n"
    "#Command: {path:text, source:text}\n"
    "#Reading: {path:text, source:text}\n"
    "#Arc: {source:text, target:text}\n"
    "#Fact: {field:text, row:#Arc}\n"
    "#Join: {left:#Arc, right:#Arc, result:#Arc}\n"
    "#Follow: #Join & {right:{source:.left.target}, result:{source:.left.source, target:.right.target}}\n"
    "#Rule: {body:#Join, timing:text, support:text}\n"
    "#Pipe: #Rule & {from:text}\n"
    "#Entail: {from:text, row:#Arc, path:text}\n"
    "#Timeline: {low:%count,high:%count,rate:%count,history:%count,watch:text,ahead:%count}\n"
    "#Crossing: {timeline:text,level:%count}\n"
    "#Representation: {keep:text,cost:%count,owner:text,model:text,when:text}\n"
    "#ScheduleCheck: {command:text,keep:text,modes:%count,dwell:%count,recorded:bool,map0:text,map1:text}\n"
    "#Invariant: {field:text}\n"
    "#EvidencePort: {from:text,to:text,kind:text,timing:text,rights:text}\n"
    "#WordPlan: {law:text,sites:%count,history:%count,seed:%count}\n"
    "#Word32: {next:%count,drive:%count}\n"
    "#Tap: {offset:%count,value:%count}\n"
    "#AffinePlan: {law:text}\n"
    "#CommitInput: {at:%count,path:text,value:_}\n"
    "#CommitSwitch: {at:%count,owner:text,model:text}\n"
    "#Authority: {inputs:text,reads:text,choose:text,publish:text,allowed:%count,corrections:%count}\n";

bool qi_has_role(Front *f, const InstInfo *in, const char *type)
{
    uint32_t t = type_lookup(f, qf_sym(f, type));
    return t != QF_BOTTOM && is_subtype(f, in->node->type, t);
}

bool qi_structural(Front *f, const InstInfo *in)
{
    QfRecUses uses = { 0 };
    qf_records(f, in->node, &in->ariths, &uses);
    bool ok = !uses.n;
    qf_records_free(&uses);
    return ok;
}

const QfNode *qi_field(Front *f, const QfNode *node, const char *name)
{
    uint32_t field = feat_resolve(f, qf_sym(f, name), node->type, NULL, NULL);
    return field == QF_BOTTOM ? NULL : node_arc(node, field);
}

/* The IR outlives the unifier. Reject embedded zeros instead of binding
 * a prefix of a different author-visible name. */
const char *qi_string(Front *f, QIr *ir, const QfNode *node, const char *name)
{
    const QfNode *v = qi_field(f, node, name);
    if (!v || f->types.v[v->type].kind != TK_TEXT || !(v->flags & NF_VALUE) || v->lo != v->hi) return NULL;
    Buf b = { 0 };
    qf_string_decode((Sym)(intptr_t)v->lo, &b);
    char *s = NULL;
    if (b.len && !memchr(b.s, 0, b.len)) {
        s = qf_alloc_raw(ir->mem, b.len + 1);
        memcpy(s, b.s, b.len + 1);
    } else qf_diag(f, true, (Loc){0}, "invalid empty or embedded zero in %s", name);
    qf_buf_free(&b);
    return s;
}

uint32_t qi_cell_index(const QIr *ir, const char *path)
{
    if (!path) return QI_NONE;
    for (uint32_t i = 0; i < ir->ncells; i++)
        if (!strcmp(ir->cells[i].path, path)) return i;
    for (uint32_t i = 0; i < ir->naliases; i++)
        if (!strcmp(ir->aliases[i].path, path)) return ir->aliases[i].cell;
    return QI_NONE;
}

static int compare_name(const void *a, const void *b)
{
    const InstInfo *const *x = a, *const *y = b;
    return strcmp((*x)->name, (*y)->name);
}

static uint32_t phenomenon(const QIr *ir, const char *name)
{
    for (uint32_t i = 0; i < ir->nphens; i++)
        if (!strcmp(ir->phens[i].name, name)) return i;
    for (uint32_t i = 0; i < ir->nlifetimes; i++)
        if (!strcmp(ir->lifetimes[i].name, name)) return ir->nphens + i;
    return QI_NONE;
}

static bool boolean(const QIr *ir, uint32_t c)
{
    return c < ir->ncells && ir->cells[c].domain == QI_SET && !ir->cells[c].inner &&
           !strcmp(ir->enums[ir->cells[c].kind].name, "bool");
}

/* Match a port on a complete path boundary. A connected port can
 * itself name the public port of another phenomenon's active model. */
static const char *suffix(const QIr *ir, const QiPort *port, const char *path)
{
    const char *owner = ir->phens[port->phen].name;
    size_t n = strlen(owner), k = strlen(port->name);
    if (strncmp(path, owner, n) || path[n] != '.') return NULL;
    path += n + 1;
    if (strncmp(path, port->name, k) || (path[k] && path[k] != '.')) return NULL;
    return path + k;
}

static const char *extend(QIr *ir, const char *a, const char *b)
{
    char *s = qf_alloc_raw(ir->mem, strlen(a) + strlen(b) + 1);
    strcpy(s, a);
    strcat(s, b);
    return s;
}

static bool resolve_path(QIr *ir, QiObservation *q)
{
    const char *path = q->path;
    for (uint32_t step = 0; step <= ir->nports; step++) {
        unsigned chosen = QI_NONE;
        const char *rest = NULL;
        for (uint32_t i = 0; i < ir->nports; i++) {
            const char *r = suffix(ir, &ir->ports[i], path);
            if (r && (!rest || r > rest)) { chosen = i; rest = r; }
        }
        const QiPort *port = rest ? &ir->ports[chosen] : NULL;
        if (port && port->state == QI_PORT_CONNECTED) {
            path = extend(ir, port->target, rest);
            continue;
        }
        if (q->mode == QI_BINDING) {
            if (!port || *rest || port->state == QI_PORT_OPEN) return false;
            q->port = chosen;
            q->owner = port->phen;
            q->binding = path;
            return true;
        }
        if (port && port->state == QI_PORT_MODEL) {
            q->owner = port->phen;
            q->port = chosen;
            const QiPhen *ph = &ir->phens[port->phen];
            q->by_model = qf_alloc(ir->mem, ph->nmodels * sizeof *q->by_model);
            for (uint32_t j = 0; j < ph->nmodels; j++) {
                uint32_t c = qi_cell_index(ir, extend(ir, port->targets[j], rest));
                if (c == QI_NONE || ir->cells[c].inner) return false;
                q->by_model[j] = c;
            }
            q->cell = q->by_model[ph->start];
            return true;
        }
        q->cell = qi_cell_index(ir, path);
        return q->cell != QI_NONE && !ir->cells[q->cell].inner;
    }
    return false;
}

static bool compile_observation(Front *f, QIr *ir, const InstInfo *in, QiObservation *q)
{
    const QfNode *node = in->node;
    const char *mode = qi_string(f, ir, node, "mode");
    *q = (QiObservation){ .name = qi_keep_string(ir, in->name), .path = qi_string(f, ir, node, "path"),
                           .lifetime = qi_string(f, ir, node, "lifetime"),
                           .cell = QI_NONE, .owner = QI_NONE, .port = QI_NONE, .quantity = QI_NONE };
    Loc loc = in->decls.v[0]->loc;
    const char *kind = qi_string(f, ir, node, "kind");
    const QfNode *limit = qi_field(f, node, "threshold");
    if (mode && !strcmp(mode, "quanta")) q->mode = QI_QUANTA;
    if (mode && !strcmp(mode, "decimal")) q->mode = QI_DECIMAL;
    if (mode && !strcmp(mode, "at_least")) q->mode = QI_AT_LEAST;
    if (limit && limit->type != f->top && q->mode != QI_AT_LEAST) return false;
    if (kind && q->mode == QI_TRUTH) return false;
    if (!q->path || (q->lifetime && phenomenon(ir, q->lifetime) == QI_NONE)) return false;
    if (mode && !strcmp(mode,"forecast")) {
        q->owner=phenomenon(ir,q->path);
        q->mode=QI_FORECAST;
        q->refresh=true;
        for (unsigned i=0; i<ir->nkernels; i++) if (ir->kernels[i].phen==q->owner) return true;
        return false;
    }
    if (mode && (!strcmp(mode, "model") || !strcmp(mode, "alive"))) {
        q->owner = phenomenon(ir, q->path);
        q->mode = !strcmp(mode, "model") ? QI_MODEL_NAME : QI_ALIVE;
        return q->owner != QI_NONE &&
               (q->mode == QI_ALIVE || (q->owner < ir->nphens && ir->phens[q->owner].nmodels));
    }
    if (mode && !strcmp(mode, "binding")) q->mode = QI_BINDING;
    else if (q->mode == QI_TRUTH && mode && strcmp(mode, "truth")) return false;
    if (!resolve_path(ir, q)) return false;
    if (q->mode == QI_BINDING) return true;
    uint32_t n = q->by_model ? ir->phens[q->owner].nmodels : 1;
    for (uint32_t m = 0; m < n; m++) {
        uint32_t c = q->by_model ? q->by_model[m] : q->cell;
        if (q->mode == QI_QUANTA || q->mode == QI_DECIMAL || q->mode == QI_AT_LEAST) {
            const QiCell *cell = &ir->cells[c];
            if (!kind || cell->domain == QI_SET || strcmp(kind, ir->kinds[cell->kind].name)) {
                qf_diag(f, true, loc, "%s: quantity kind %s does not match %s", in->name, kind ? kind : "(missing)", q->path);
                return false;
            }
            q->quantity = cell->kind;
            if (q->mode == QI_AT_LEAST) {
                if (!limit || !(limit->flags & NF_VALUE) || limit->lo != limit->hi ||
                    limit->lo == Q_NINF || limit->lo == Q_INF ||
                    f->types.v[limit->type].kind != TK_KIND || strcmp(f->types.v[limit->type].name, kind)) {
                    qf_diag(f, true, loc, "%s: threshold must be a point of kind %s", in->name, kind);
                    return false;
                }
                q->threshold = limit->lo;
            }
            continue;
        }
        if (!boolean(ir, c)) {
            qf_diag(f, true, loc, "%s: %s must have type bool", in->name, q->path);
            return false;
        }
    }
    return true;
}

/* Reverse traversal through narrowing edges. A one-way input
 * contributes to its output but cannot inherit that output's causes. */
static void dependencies(QIr *ir, QiObservation *q, const uint32_t *start)
{
    q->structural = q->owner != QI_NONE || q->lifetime;
    if (q->cell == QI_NONE) return;
    uint32_t *queue = qf_xcalloc(ir->ncells, sizeof *queue);
    bool *seen = qf_xcalloc(ir->ncells, sizeof *seen);
    uint32_t n = 0;
    uint32_t count = q->by_model ? ir->phens[q->owner].nmodels : 1;
    for (uint32_t m = 0; m < count; m++) {
        uint32_t c = q->by_model ? q->by_model[m] : q->cell;
        if (!seen[c]) { seen[c] = true; queue[n++] = c; }
    }
    for (uint32_t i = 0; i < n; i++) {
        uint32_t c = queue[i];
        if (ir->cells[c].model != QI_NONE) q->structural = true;
        for (uint32_t j = start[c]; j < start[c+1]; j++) {
            const QiDep *dep = &ir->deps[j];
            if (dep->kernel) { q->refresh = true; continue; }
            if (dep->use != QI_NARROWS) continue;
            const QiProp *pr = &ir->props[dep->node];
            if (pr->model != QI_NONE) q->structural = true;
            if (pr->cover) q->refresh = true;
            for (unsigned k = 0; k < 3; k++) {
                uint32_t x = pr->cell[k];
                if (x != QI_NONE && !seen[x]) { seen[x] = true; queue[n++] = x; }
            }
        }
    }
    for (uint32_t i = 0; i < ir->nops && !q->refresh; i++) {
        const QiOpUse *op = &ir->ops[i];
        if (op->why) continue;
        for (uint32_t j = 0; j < op->nbinds; j++)
            if (op->binds[j].role == QK_OUT && op->binds[j].cell < ir->ncells && seen[op->binds[j].cell])
                q->refresh = true;
    }
    q->dependencies = qf_alloc(ir->mem, n * sizeof *q->dependencies);
    for (uint32_t i = 0; i < ir->ncells; i++) if (seen[i])
        q->dependencies[q->ndependencies++] = i;
    free(seen);
    free(queue);
}

bool qi_compile_queries(Front *f, QIr *ir)
{
    const InstInfo **order = qf_xcalloc(f->insts.n + 1, sizeof *order);
    size_t n = 0, lives = 0, timelines = 0;
    for (size_t i = 0; i < f->insts.n; i++) {
        const InstInfo *in = &f->insts.v[i];
        order[i] = in;
        n += qi_has_role(f, in, "quad.#Observe");
        n += qi_has_role(f, in, "quad.#Crossing");
        timelines += qi_has_role(f, in, "quad.#Timeline");
        lives += qi_has_role(f, in, "quad.#Lifetime");
    }
    qsort(order, f->insts.n, sizeof *order, compare_name);
    if (timelines) ir->timelines = qf_alloc(ir->mem,timelines*sizeof *ir->timelines);
    for (size_t i=0; i<f->insts.n; i++) {
        const InstInfo *in=order[i];
        if (!qi_has_role(f,in,"quad.#Timeline")) continue;
        QiTimeline *t=ir->timelines+ir->ntimelines++;
        const QfNode *lo=qi_field(f,in->node,"low"), *hi=qi_field(f,in->node,"high");
        t->name=qi_keep_string(ir,in->name);
        t->watch=qi_string(f,ir,in->node,"watch");
        t->dependency=QI_NONE;
        if (!qi_structural(f,in) || !lo || !hi || lo->lo!=lo->hi || hi->lo!=hi->hi || lo->lo>hi->hi ||
            lo->lo < -INT64_MAX/4 || hi->hi > INT64_MAX/4 ||
            !qi_count(f,in->node,"rate",0,1000000,UINT32_MAX,&t->rate) ||
            !qi_count(f,in->node,"history",0,4096,64,&t->history) ||
            !qi_count(f,in->node,"ahead",0,1000000,0,&t->ahead))
            qf_diag(f,true,in->decls.v[0]->loc,"%s: invalid timeline interval, rate or history",in->name);
        else t->initial=(QInterval){lo->lo,hi->hi};
    }
    if (lives) ir->lifetimes = qf_alloc(ir->mem, lives * sizeof *ir->lifetimes);
    if (n) ir->observations = qf_alloc(ir->mem, n * sizeof *ir->observations);
    for (size_t i = 0; i < f->insts.n; i++) {
        const InstInfo *in = order[i];
        if (!qi_has_role(f, in, "quad.#Lifetime")) continue;
        const char *when = qi_string(f, ir, in->node, "when");
        if (!qi_structural(f, in) || strlen(in->name) > 255 ||
            (when && !boolean(ir, qi_cell_index(ir, when))) || phenomenon(ir, in->name) != QI_NONE) {
            qf_diag(f, true, in->decls.v[0]->loc, "%s: invalid lifetime or guard", in->name);
            continue;
        }
        ir->lifetimes[ir->nlifetimes++] = (QiLifetime){qi_keep_string(ir, in->name), when};
    }
    for (size_t i = 0; i < f->insts.n; i++) {
        const InstInfo *in = order[i];
        if (qi_has_role(f,in,"quad.#Crossing")) {
            const char *name=qi_string(f,ir,in->node,"timeline");
            uint32_t k=!name && timelines==1 ? 0 : qt_find(ir,name);
            const QfNode *level=qi_field(f,in->node,"level");
            if (!qi_structural(f,in) || k==QI_NONE || !level || level->lo!=level->hi ||
                level->lo < -INT64_MAX/4 || level->hi > INT64_MAX/4 || qi_has_role(f,in,"quad.#Observe")) {
                qf_diag(f,true,in->decls.v[0]->loc,"%s: a crossing needs one timeline and a level",in->name);
                continue;
            }
            ir->observations[ir->nobservations++]=(QiObservation){.name=qi_keep_string(ir,in->name),
                .path=ir->timelines[k].name, .mode=QI_CROSSING, .owner=k,
                .cell=QI_NONE, .port=QI_NONE, .quantity=QI_NONE, .threshold=level->lo, .refresh=true};
            continue;
        }
        if (!qi_has_role(f, in, "quad.#Observe")) continue;
        QiObservation *q = &ir->observations[ir->nobservations];
        size_t before = f->nerrors;
        if (qi_structural(f, in) && compile_observation(f, ir, in, q)) ir->nobservations++;
        else if (before == f->nerrors) qf_diag(f, true, in->decls.v[0]->loc,
            "%s: unknown observation path, lifetime or unsupported declaration (%s)", in->name, q->path ? q->path : "missing");
    }
    if (ir->nobservations) {
        uint32_t *start = qf_xcalloc(ir->ncells + 1, sizeof *start);
        for (uint32_t i = 0; i < ir->ndeps; i++) start[ir->deps[i].cell + 1]++;
        for (uint32_t i = 0; i < ir->ncells; i++) start[i+1] += start[i];
        for (uint32_t i = 0; i < ir->nobservations; i++) dependencies(ir, &ir->observations[i], start);
        free(start);
        for (uint32_t i = 0; i < ir->nops; i++) {
            QiOpUse *op = &ir->ops[i];
            if (op->why) continue;
            for (uint32_t j = 0; j < op->nbinds; j++)
                if (op->binds[j].role == QK_OUT && qo_requirement(ir, op->binds[j].cell).mode != QG_NONE)
                    op->observed = true;
        }
    }
    for (unsigned j=0; j<ir->ntimelines; j++) {
        QiTimeline *t=ir->timelines+j;
        if (!t->watch) continue;
        t->dependency=qo_find(ir,t->watch);
        if (t->dependency==QI_NONE || ir->observations[t->dependency].mode==QI_CROSSING)
            qf_diag(f,true,order[0]->decls.v[0]->loc,"%s: invalid timeline dependency %s",t->name,t->watch);
    }
    bool ok = !f->nerrors && qi_compile_affine(f,ir,order) && qi_compile_word(f,ir,order);
    if (ok) ok = qi_compile_relation(f,ir,order);
    if (ok) ok = qi_compile_authority(f, ir, order) && qi_compile_fidelity(f,ir,order);
    if (ok) ok = qi_compile_facts(f, ir, order) && qi_compile_rules(f, ir, order) && qi_feedback(f, ir, order);
    if (ok) ok = qi_compile_ports(f,ir,order);
    free(order);
    return ok && !f->nerrors;
}
