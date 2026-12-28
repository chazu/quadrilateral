#include <stdio.h>

#include "front/queries.h"
#include "observe/guard.h"
#include "quad/time.h"

/* The IR as text, and the entry point of the front end (ADR 0016). */

static void put_value(Buf *b, const QIr *ir, const QiCell *c)
{
    if (c->domain == QI_SET) {
        const QiEnum *en = &ir->enums[c->kind];
        bool first = true;
        for (uint32_t a = 0; a < en->natoms; a++)
            if (c->mask >> a & 1) {
                qf_buf_printf(b, "%s%s", first ? "" : " | ", en->atoms[a]);
                first = false;
            }
        return;
    }
    if (c->domain == QI_FLOAT && ir->kinds[c->kind].floating) {
        /* an inner value of 18 digits has the whole range, and a condition on it has a sign range */
        static const struct { int64_t lo, hi; const char *text; } signs[] = {
            { Q_NINF, Q_INF, "any" }, { Q_NINF, -1, "< 0" }, { Q_NINF, 0, "<= 0" }, { 1, Q_INF, "> 0" }, { 0, Q_INF, ">= 0" }, { 0, 0, "0" },
        };
        for (size_t i = 0; i < sizeof signs / sizeof signs[0]; i++)
            if (c->base.lo == signs[i].lo && c->base.hi == signs[i].hi) {
                qf_buf_puts(b, signs[i].text);
                return;
            }
        qf_buf_puts(b, "a range that is not a sign range");
        return;
    }
    int scale = ir->kinds[c->kind].scale;
    char lo[64], hi[64];
    q_format_decimal(c->base.lo, scale, lo, sizeof lo);
    q_format_decimal(c->base.hi, scale, hi, sizeof hi);
    if (c->base.lo == Q_NINF && c->base.hi == Q_INF) qf_buf_puts(b, "any");
    else if (c->base.lo == c->base.hi) qf_buf_puts(b, lo);
    else if (c->base.hi == Q_INF) qf_buf_printf(b, ">= %s", lo);
    else if (c->base.lo == Q_NINF) qf_buf_printf(b, "<= %s", hi);
    else qf_buf_printf(b, "%s .. %s", lo, hi);
}

static const char *cell_path(const QIr *ir, uint32_t c) { return c == QI_NONE ? "nothing" : ir->cells[c].path; }

char *qi_text(const QIr *ir)
{
    static const char *const rounding[] = { "half-even", "floor", "ceiling", "zero" };
    static const char *const ops[] = { "", "+", "-", "*", "/" };
    static const char *const roles[] = { "in", "out", "state", "stock", "link" };
    static const char *const uses[] = { "narrowed by", "read by", "written by", "transferred by" };
    Buf b = { 0 };
    qf_buf_printf(&b, "quadrilateral ir 1\ntick 10^%d s\n", ir->tick_scale);
    for (uint32_t i = 0; i < ir->nbases; i++) qf_buf_printf(&b, "base %s\n", ir->bases[i]);
    for (uint32_t i = 0; i < ir->nkinds; i++) {
        const QiKind *k = &ir->kinds[i];
        if (k->floating) qf_buf_printf(&b, "kind %s: %s, 18 digits, anonymous", k->name, k->dimension);
        else
            qf_buf_printf(&b, "kind %s: %s, scale %d%s%s", k->name, k->dimension, k->scale, k->conserved ? ", conserved" : "",
                          k->anonymous ? ", anonymous" : "");
        if (k->rounding) qf_buf_printf(&b, ", %s", rounding[k->rounding & 3]);
        qf_buf_putc(&b, '\n');
    }
    for (uint32_t i = 0; i < ir->nenums; i++) {
        qf_buf_printf(&b, "enumeration %s:", ir->enums[i].name);
        for (uint32_t a = 0; a < ir->enums[i].natoms; a++) qf_buf_printf(&b, " %s", ir->enums[i].atoms[a]);
        qf_buf_putc(&b, '\n');
    }
    for (uint32_t p = 0; p < ir->nphens; p++) {
        const QiPhen *ph = &ir->phens[p];
        qf_buf_printf(&b, "phenomenon %s: %s\n", ph->name, ph->type);
        for (uint32_t m = 0; m < ph->nmodels; m++)
            qf_buf_printf(&b, "  model %s%s\n", ph->models[m], m == ph->start ? ", active at the start" : "");
        for (uint32_t i = 0; i < ir->ncells; i++) {
            const QiCell *c = &ir->cells[i];
            if (c->phen != p) continue;
            qf_buf_printf(&b, "  %s %s: %s = ", c->stock ? "stock" : c->inner ? "inner" : c->derived ? "derived" : "cell", c->path,
                          c->domain == QI_SET ? ir->enums[c->kind].name : ir->kinds[c->kind].name);
            put_value(&b, ir, c);
            qf_buf_putc(&b, '\n');
        }
        for (uint32_t i = 0; i < ir->naliases; i++)
            if (ir->cells[ir->aliases[i].cell].phen == p)
                qf_buf_printf(&b, "  alias %s = %s\n", ir->aliases[i].path, ir->cells[ir->aliases[i].cell].path);
        for (uint32_t i = 0; i < ir->nports; i++) {
            const QiPort *pt = &ir->ports[i];
            if (pt->phen != p) continue;
            qf_buf_printf(&b, "  port %s: %s, ", pt->name, pt->type);
            if (pt->state == QI_PORT_CONNECTED) qf_buf_printf(&b, "connected to %s\n", pt->target);
            else if (pt->state == QI_PORT_MODEL) {
                qf_buf_puts(&b, "the port of the active model:");
                for (uint32_t m = 0; m < ph->nmodels; m++)
                    qf_buf_printf(&b, "%s %s -> %s", m ? "," : "", ph->models[m], pt->targets[m]);
                qf_buf_putc(&b, '\n');
            } else qf_buf_puts(&b, pt->state == QI_PORT_VIEW ? "a view\n" : "open\n");
        }
        for (uint32_t i = 0; i < ir->nprops; i++) {
            const QiProp *pr = &ir->props[i];
            if (pr->phen != p) continue;
            qf_buf_printf(&b, "  propagator P%u, in an epoch", i);
            /* an operation of a kernel computes its law (ADR 0029): it runs only with no kernel */
            if (pr->cover && !ir->ops[pr->cover - 1].observed) qf_buf_puts(&b, ", with no kernel");
            if (pr->model != QI_NONE)
                qf_buf_printf(&b, ", in the model %s.%s", ir->phens[pr->mphen].name, ir->phens[pr->mphen].models[pr->model]);
            if (pr->oneway) qf_buf_puts(&b, ", one way");     /* it computes the left side only (ADR 0025) */
            if (pr->op >= QI_IN_RANGE) {
                /* a truth value (ADR 0022) */
                qf_buf_printf(&b, ": %s <=> ", cell_path(ir, pr->cell[0]));
                const QiCell *x = &ir->cells[pr->cell[1]];
                if (pr->op == QI_IN_RANGE) {
                    QiCell r = *x;
                    r.base = pr->range;
                    qf_buf_printf(&b, "%s is ", x->path);
                    put_value(&b, ir, &r);
                } else if (pr->op == QI_IN_SET) {
                    QiCell r = *x;
                    r.mask = pr->mask;
                    qf_buf_printf(&b, "%s is ", x->path);
                    put_value(&b, ir, &r);
                } else if (pr->op == QI_NOT) qf_buf_printf(&b, "!%s", x->path);
                else qf_buf_printf(&b, "%s %s %s", x->path, pr->op == QI_AND ? "&&" : "||", cell_path(ir, pr->cell[2]));
                qf_buf_printf(&b, "\n    law %s: %s\n", pr->name, pr->law);
                continue;
            }
            qf_buf_printf(&b, ": %s %s %s", cell_path(ir, pr->cell[0]),
                          pr->op == QI_LESS_EQUAL ? "<=" : pr->op == QI_LESS ? "<" : "=", cell_path(ir, pr->cell[1]));
            if (pr->op >= QI_SUM && pr->op <= QI_QUOTIENT) qf_buf_printf(&b, " %s %s", ops[pr->op], cell_path(ir, pr->cell[2]));
            qf_buf_printf(&b, "\n    law %s: %s\n", pr->name, pr->law);
        }
        for (uint32_t i = 0; i < ir->nkernels; i++) {
            const QiKernelUse *k = &ir->kernels[i];
            if (k->phen != p) continue;
            qf_buf_printf(&b, "  kernel K%u, at a boundary", i);
            if (k->model != QI_NONE) qf_buf_printf(&b, ", in the model %s", ph->models[k->model]);
            qf_buf_printf(&b, ": %s", k->kernel);
            if (k->size) qf_buf_printf(&b, ", for %u cells", k->size);
            qf_buf_putc(&b, '\n');
            for (uint32_t s = 0; s < k->nbinds; s++) {
                const QiBind *bd = &k->binds[s];
                qf_buf_printf(&b, "    %s %s = %s", roles[bd->role], bd->slot, cell_path(ir, bd->cell));
                /* behind a port of the active model: the cell for each model */
                if (bd->mcells) qf_buf_printf(&b, ", by the model of %s:", ir->phens[bd->mphen].name);
                for (uint32_t m = 0; bd->mcells && m < ir->phens[bd->mphen].nmodels; m++)
                    qf_buf_printf(&b, "%s %s -> %s", m ? "," : "", ir->phens[bd->mphen].models[m], cell_path(ir, bd->mcells[m]));
                qf_buf_putc(&b, '\n');
            }
            for (uint32_t t = 0; t < k->ntransfers; t++) {
                qf_buf_printf(&b, "    transfer %s: %s -> %s%s", k->transfers[t].name, cell_path(ir, k->transfers[t].from),
                              cell_path(ir, k->transfers[t].to), k->transfers[t].conserved ? ", conserved" : "");
                if (k->transfers[t].ratio != QI_NONE)
                    qf_buf_printf(&b, ", at the rate %s times the ratio %s, with the tolerance %s",
                                  cell_path(ir, k->transfers[t].rate), cell_path(ir, k->transfers[t].ratio),
                                  cell_path(ir, k->transfers[t].tolerance));
                else if (k->transfers[t].rate != QI_NONE)
                    qf_buf_printf(&b, ", at the rate %s, with the tolerance %s", cell_path(ir, k->transfers[t].rate),
                                  cell_path(ir, k->transfers[t].tolerance));
                else if (k->transfers[t].stated) qf_buf_printf(&b, ", stated by %s", k->transfers[t].stated);
                /* the gains (ADR 0024) */
                if (k->transfers[t].gain[0] != QI_NONE)
                    qf_buf_printf(&b, ", with the gain %s", cell_path(ir, k->transfers[t].gain[0]));
                if (k->transfers[t].gain[1] != QI_NONE)
                    qf_buf_printf(&b, ", with the gain %s", cell_path(ir, k->transfers[t].gain[1]));
                for (uint32_t m = 0; m < k->transfers[t].nmore; m++)
                    qf_buf_printf(&b, ", with the gain %s", cell_path(ir, k->transfers[t].more[m]));
                if (k->transfers[t].watched) qf_buf_puts(&b, ", watched for turns");
                qf_buf_putc(&b, '\n');
            }
            /* the gains of the loops that the kernel owns, and of its flows (ADR 0025) */
            for (uint32_t r = 0; r < k->ngains; r++) {
                const QiGain *gn = &k->gains[r];
                if (gn->kind == QI_GAIN_LOOP)
                    qf_buf_printf(&b, "    loop %u: row %s, column %s, the gain %s%s\n", gn->loop, cell_path(ir, gn->row),
                                  cell_path(ir, gn->column), cell_path(ir, gn->cell), gn->minus ? ", minus" : "");
                else if (gn->kind == QI_GAIN_RATE)
                    qf_buf_printf(&b, "    loop %u: the rate %s\n", gn->loop, cell_path(ir, gn->cell));
                else if (gn->kind == QI_GAIN_LEVEL)
                    qf_buf_printf(&b, "    loop %u: the value of %s, %s\n", gn->loop, cell_path(ir, gn->row), cell_path(ir, gn->cell));
                else if (gn->kind == QI_GAIN_OWN)
                    qf_buf_printf(&b, "    loop %u: the transfer %s on %s%s\n", gn->loop, k->transfers[gn->transfer].name,
                                  cell_path(ir, gn->row), gn->minus ? ", minus" : "");
                else if (gn->kind == QI_GAIN_NET)
                    qf_buf_printf(&b, "    loop %u: the net flow on %s, %s\n", gn->loop, cell_path(ir, gn->row), cell_path(ir, gn->cell));
                else if (gn->kind == QI_GAIN_TOL)
                    qf_buf_printf(&b, "    loop %u: the tolerance %s\n", gn->loop, cell_path(ir, gn->cell));
                else if (gn->cell != QI_NONE)
                    qf_buf_printf(&b, "    transfer %s: its gain %s\n", k->transfers[gn->transfer].name, cell_path(ir, gn->cell));
                else
                    qf_buf_printf(&b, "    transfer %s: no gain\n", k->transfers[gn->transfer].name);
            }
        }
        /* the operations of kernels that compute laws of the phenomenon (ADR 0029) */
        for (uint32_t i = 0; i < ir->nops; i++) {
            const QiOpUse *u = &ir->ops[i];
            if (u->phen != p) continue;
            qf_buf_printf(&b, "  operation %s.%s", u->kernel, u->operation);
            if (u->model != QI_NONE) qf_buf_printf(&b, ", in the model %s", ph->models[u->model]);
            if (u->why) qf_buf_printf(&b, ": not in use, the laws run: %s\n", u->why);
            else {
                qf_buf_puts(&b, ", in an epoch: computes");
                for (uint32_t l = 0; l < u->nlaws; l++) qf_buf_printf(&b, "%s %s", l ? "," : "", u->laws[l]);
                qf_buf_putc(&b, '\n');
            }
            if (u->observed) {
                static const char *const need[] = {"unobserved", "exact range", "whole quanta", "threshold"};
                for (uint32_t j = 0; j < u->nbinds; j++) if (u->binds[j].role == QK_OUT) {
                    QgProjection g = qo_requirement(ir, u->binds[j].cell);
                    qf_buf_printf(&b, "    retain laws: %s needs enclosure and %s, audit at settlement\n",
                                  cell_path(ir, u->binds[j].cell), need[g.mode]);
                }
            }
            for (uint32_t s = 0; s < u->nbinds; s++)
                qf_buf_printf(&b, "    %s %s = %s\n", roles[u->binds[s].role], u->binds[s].slot, cell_path(ir, u->binds[s].cell));
        }
        for (uint32_t i = 0; i < ir->nmaps; i++) {
            const QiMap *mp = &ir->maps[i];
            if (mp->phen != p) continue;
            qf_buf_printf(&b, "  map %s, at a switch: %s -> %s, %s", mp->name, ph->models[mp->from], ph->models[mp->to],
                          mp->kernel);
            if (mp->size) qf_buf_printf(&b, ", for %u cells", mp->size);
            if (mp->when.path) {
                /* the condition: the cell, and the atoms or the range that make it true */
                const QiCell *c = &ir->cells[mp->when.cell];
                qf_buf_printf(&b, ", when %s.%s is ", ph->name, mp->when.path);
                if (c->domain == QI_SET) {
                    bool first = true;
                    for (uint32_t a = 0; a < ir->enums[c->kind].natoms; a++)
                        if (mp->when.mask >> a & 1) {
                            qf_buf_printf(&b, "%s%s", first ? "" : " | ", ir->enums[c->kind].atoms[a]);
                            first = false;
                        }
                } else {
                    char range[160];
                    qi_format_interval(mp->when.range, ir->kinds[c->kind].scale, range, sizeof range);
                    qf_buf_puts(&b, range);
                }
            }
            qf_buf_putc(&b, '\n');
            for (uint32_t s2 = 0; s2 < mp->nbinds; s2++)
                qf_buf_printf(&b, "    %s %s = %s\n", roles[mp->binds[s2].role], mp->binds[s2].slot,
                              cell_path(ir, mp->binds[s2].cell));
        }
    }
    for (uint32_t i=0; i<ir->ntimelines; i++) {
        const QiTimeline *t=ir->timelines+i;
        qf_buf_printf(&b,"timeline %s range=[%lld,%lld] speed=%u per tick history=%u ahead=%u watch=%s\n",
                      t->name,(long long)t->initial.lo,(long long)t->initial.hi,t->rate,t->history,t->ahead,t->watch?t->watch:"none");
    }
    for (uint32_t i = 0; i < ir->nlifetimes; i++)
        qf_buf_printf(&b, "lifetime %s when %s\n", ir->lifetimes[i].name,
                      ir->lifetimes[i].when ? ir->lifetimes[i].when : "external");
    for (uint32_t i = 0; i < ir->nobservations; i++) {
        const QiObservation *v = &ir->observations[i];
        static const char *const modes[] = {"bool", "model", "binding", "alive", "quanta", "decimal", "at_least", "forecast", "crossing"};
        qf_buf_printf(&b, "observe %s: %s %s", v->name, modes[v->mode], v->path);
        if (v->by_model) {
            const QiPhen *p = &ir->phens[v->owner];
            for (uint32_t m = 0; m < p->nmodels; m++)
                qf_buf_printf(&b, " %s -> %s", p->models[m], ir->cells[v->by_model[m]].path);
        } else if (v->cell != QI_NONE) qf_buf_printf(&b, " -> %s", ir->cells[v->cell].path);
        if (v->mode == QI_CROSSING) qf_buf_printf(&b," level=%lld tick=10^%d s",(long long)v->threshold,ir->tick_scale);
        if (v->mode == QI_FORECAST) qf_buf_printf(&b, " tentative, tick 10^%d s", ir->tick_scale);
        if (v->quantity != QI_NONE) {
            const QiKind *k = &ir->kinds[v->quantity];
            qf_buf_printf(&b, " kind %s scale %d", k->name, k->scale);
            if (v->mode == QI_AT_LEAST) {
                char limit[80];
                q_format_decimal(v->threshold, k->scale, limit, sizeof limit);
                qf_buf_printf(&b, " threshold %s", limit);
            }
        }
        if (v->lifetime) qf_buf_printf(&b, " while %s", v->lifetime);
        if (v->refresh) qf_buf_puts(&b, " refresh on sample");
        if (v->structural) qf_buf_puts(&b, " rebind on structure");
        qf_buf_putc(&b, '\n');
    }
    for (uint32_t i = 0; i < ir->nobservations; i++) {
        const QiObservation *v = &ir->observations[i];
        qf_buf_printf(&b, "reads %s", v->name);
        for (uint32_t j = 0; j < v->ndependencies; j++)
            qf_buf_printf(&b, " %s", ir->cells[v->dependencies[j]].path);
        qf_buf_putc(&b, '\n');
    }
    qi_ports_text(&b,ir);
    qi_word_text(&b,ir);
    qi_affine_text(&b,ir);
    qi_relation_text(&b, ir);
    qi_facts_text(&b, ir);
    qf_buf_puts(&b, "dependencies\n");
    for (uint32_t i = 0; i < ir->ndeps; i++) {
        const QiDep *d = &ir->deps[i];
        bool first = !i || ir->deps[i - 1].cell != d->cell;
        bool same = !first && ir->deps[i - 1].use == d->use;
        if (first) qf_buf_printf(&b, "%s  %s: ", i ? "\n" : "", ir->cells[d->cell].path);
        if (same) qf_buf_puts(&b, ", ");
        else qf_buf_printf(&b, "%s%s ", first ? "" : "; ", uses[d->use]);
        qf_buf_printf(&b, "%c%u", d->kernel ? 'K' : 'P', d->node);
    }
    if (ir->ndeps) qf_buf_putc(&b, '\n');
    return b.s;
}

void qi_format_interval(QInterval v, int scale, char *out, size_t len)
{
    char lo[64], hi[64];
    q_format_decimal(v.lo, scale, lo, sizeof lo);
    q_format_decimal(v.hi, scale, hi, sizeof hi);
    if (v.lo == Q_NINF && v.hi == Q_INF) snprintf(out, len, "unknown");
    else if (v.lo == v.hi) snprintf(out, len, "%s", lo);
    else if (v.lo != Q_NINF && v.hi != Q_INF && v.hi - v.lo == 1) snprintf(out, len, "~%s", lo);
    else if (v.hi == Q_INF) snprintf(out, len, ">= %s", lo);
    else if (v.lo == Q_NINF) snprintf(out, len, "<= %s", hi);
    else snprintf(out, len, "%s .. %s", lo, hi);
}

const char *qi_unit(const char *dimension)
{
    static const char *const known[][2] = {
        { "1", "" },
        { "m^2 kg s^-2", "J" },
        { "m^2 kg s^-3", "W" },
        { "m^2 kg s^-2 K^-1", "J/K" },
        { "m^2 kg s^-3 K^-1", "W/K" },
        { "m kg s^-2", "N" },
        { "m^-1 kg s^-2", "Pa" },
        { "s^-1", "Hz" },
        { "m^2 kg s^-3 A^-1", "V" },
        { "m^2 kg s^-3 A^-2", "ohm" },
        { "s A", "C" },
    };
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++)
        if (!strcmp(dimension, known[i][0])) return known[i][1];
    return dimension;
}

void qi_free(QIr *ir)
{
    if (ir) qf_arena_free(ir->mem);
}

QIr *qi_compile(const char *const *names, const char *const *sources, size_t n, const QiOptions *opt, char **diagnostics)
{
    Front *f = qf_new();
    f->program = true;
    QIr *ir = qf_load(f, names, sources, n) ? qf_elaborate(f, opt) : NULL;
    if (diagnostics) {
        Buf b = { 0 };
        qf_buf_puts(&b, "");
        for (size_t i = 0; i < f->diags.n; i++) qf_buf_printf(&b, "%s\n", f->diags.v[i].msg);
        *diagnostics = b.s;
    }
    qf_free(f);
    return ir;
}
