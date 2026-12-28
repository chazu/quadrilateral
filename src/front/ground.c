#include "front/queries.h"
#include "observe/finite.h"

/* A bounded search over Boolean factors. Each factor has at most three
 * distinct cells. An alias occupies one variable even when repeated in
 * an equation. Eliminate a private branch only after finding a witness
 * for its entire public row. */
enum { VARIABLES = 192, FACTORS = 512, SEARCH_LIMIT = 1048576 };
typedef struct {
    uint8_t cell[3], count, allowed;
} Factor;
typedef struct {
    Factor factors[FACTORS];
    uint32_t *index;
    uint8_t order[VARIABLES];
    unsigned variables, visible, count;
    const QIr *ir;
    QiRelation *law;
    const char *problem;
} Search;

static bool compile_factor(Search *s, const QiProp *p)
{
    if (p->oneway || p->cover || p->model != QI_NONE || s->count == FACTORS) return false;
    Factor *g = &s->factors[s->count++];
    unsigned col[3] = {0};
    for (unsigned i = 0; i < 3; i++) if (p->cell[i] != QI_NONE) {
        unsigned c = s->index[p->cell[i]], j = 0;
        while (j < g->count && g->cell[j] != c) j++;
        if (j == g->count) g->cell[g->count++] = c;
        col[i] = j;
    }
    for (unsigned row = 0; row < (1u << g->count); row++) {
        bool z = (row >> col[0]) & 1, x = (row >> col[1]) & 1, y = (row >> col[2]) & 1;
        bool ok;
        switch (p->op) {
        case QI_EQUAL: ok = z == x; break;
        case QI_NOT: ok = z != x; break;
        case QI_AND: ok = z == (x && y); break;
        case QI_OR: ok = z == (x || y); break;
        case QI_IN_SET: ok = z == !!(p->mask & qp_bit(x)); break;
        default: return false;
        }
        if (ok) g->allowed |= 1u<<row;
    }
    return true;
}

static bool narrow(const Search *s, uint8_t *d)
{
    bool changed;
    do {
        changed = false;
        for (unsigned i = 0; i < s->count; i++) {
            const Factor *f = &s->factors[i];
            uint8_t supports[3] = {0};
            unsigned rows = f->allowed;
            while (rows) {
                unsigned row = __builtin_ctz(rows);
                rows &= rows-1;
                unsigned j = 0;
                while (j < f->count && (d[f->cell[j]] & (1u << ((row>>j)&1)))) j++;
                if (j == f->count) for (j = 0; j < f->count; j++) supports[j] |= 1u << ((row>>j)&1);
            }
            for (unsigned j = 0; j < f->count; j++) {
                if (!supports[j]) return false;
                if (d[f->cell[j]] != supports[j]) {
                    d[f->cell[j]] = supports[j];
                    changed = true;
                }
            }
        }
    } while (changed);
    return true;
}

static void emit(Search *s, const uint8_t *d)
{
    QiRelation *r = s->law;
    unsigned x = 0, u = 0, y = 0, value = 0, reading = 0;
    for (unsigned i = 0; i < r->registers; i++) {
        x |= (d[s->index[r->reg[i].before.cell]] == 2) << i;
        y |= (d[s->index[r->reg[i].after]] == 2) << i;
    }
    for (unsigned i = 0; i < r->commands; i++) u |= (d[s->index[r->command[i].cell]] == 2) << i;
    for (unsigned i = 0; i < r->readings; i++) reading |= (d[s->index[r->reading[i].cell]] == 2) << i;
    for (unsigned i = 0; i < r->outputs; i++)
        value |= (d[s->index[s->ir->observations[r->field[i]].cell]] == 2) << i;
    if ((r->legal & qp_bit(x)) && (r->value[x] != value || r->sensor[x] != reading)) {
        s->problem = "an observation or reading depends on a choice outside the current state";
        return;
    }
    r->legal |= qp_bit(x);
    r->value[x] = value;
    r->sensor[x] = reading;
    if (!(r->next[x][u] & qp_bit(y))) r->rows++;
    r->next[x][u] |= qp_bit(y);
}

static bool search(Search *s, uint8_t *d)
{
    if (++s->law->search_nodes > SEARCH_LIMIT) {
        s->problem = "finite search budget exhausted, no exact answer";
        return false;
    }
    if (!narrow(s,d)) return false;
    unsigned i = 0;
    while (i < s->variables && d[s->order[i]] != 3) i++;
    if (i == s->variables) { emit(s,d); return true; }
    uint8_t branch[VARIABLES];
    memcpy(branch,d,s->variables);
    branch[s->order[i]] = 1;
    bool found = search(s,branch);
    if (s->problem || (found && i >= s->visible)) return found;
    d[s->order[i]] = 2;
    return search(s,d) || found;
}

/* Terminal states can be read directly from their registers. A computed
 * field at a dead end has no defining row and cannot be guessed. */
static bool terminal(const Search *s, unsigned x)
{
    QiRelation *r = s->law;
    for (unsigned i = 0; i < r->outputs + r->readings; i++) {
        unsigned c = i < r->outputs ? s->ir->observations[r->field[i]].cell : r->reading[i-r->outputs].cell;
        unsigned j = 0;
        while (j < r->registers && r->reg[j].before.cell != c) j++;
        if (j == r->registers) return false;
        if (i < r->outputs) r->value[x] |= ((x>>j)&1) << i;
        else r->sensor[x] |= ((x>>j)&1) << (i - r->outputs);
    }
    return true;
}

bool qi_ground_relation(Front *f, QIr *ir, const InstInfo *first)
{
    QiRelation *r = ir->relation;
    Search s = {.ir=ir, .law=r};
    s.index = qf_xcalloc(ir->ncells+1,sizeof *s.index);
    bool *owners = qf_xcalloc(ir->nphens+1,sizeof *owners);
    bool *visible = qf_xcalloc(ir->ncells+1,sizeof *visible);
    for (unsigned i = 0; i < r->registers; i++)
        visible[r->reg[i].before.cell] = visible[r->reg[i].after] = true;
    for (unsigned i = 0; i < r->commands; i++) visible[r->command[i].cell] = true;
    for (unsigned i = 0; i < r->readings; i++) visible[r->reading[i].cell] = true;
    for (unsigned i = 0; i < r->outputs; i++) visible[ir->observations[r->field[i]].cell] = true;
    for (uint32_t i = 0; i < ir->ncells; i++) if (visible[i]) owners[ir->cells[i].phen] = true;
    /* Follow typed interactions in either direction. Independent physical
     * quantities can coexist with the finite part of a program. */
    bool changed;
    do {
        changed = false;
        for (unsigned i = 0; i < ir->nprops; i++) {
            const QiProp *p = &ir->props[i];
            bool touch = owners[p->phen];
            for (unsigned j = 0; j < 3; j++)
                if (p->cell[j] != QI_NONE) touch |= owners[ir->cells[p->cell[j]].phen];
            if (!touch) continue;
            if (!owners[p->phen]) { owners[p->phen] = true; changed = true; }
            for (unsigned j = 0; j < 3; j++) if (p->cell[j] != QI_NONE) {
                unsigned k = ir->cells[p->cell[j]].phen;
                if (!owners[k]) { owners[k] = true; changed = true; }
            }
        }
    } while (changed);
    for (unsigned i = 0; i < ir->nkernels; i++) {
        const QiKernelUse *k = &ir->kernels[i];
        if (owners[k->phen]) s.problem = "kernel effects are not finite truth functions";
        for (unsigned j = 0; j < k->nbinds; j++)
            if (k->binds[j].cell < ir->ncells && owners[ir->cells[k->binds[j].cell].phen])
                s.problem = "kernel binding crosses a finite boundary";
    }
    uint8_t domains[VARIABLES] = {0};
    for (unsigned pass = 0; pass < 2 && !s.problem; pass++) {
        for (unsigned i = 0; i < ir->ncells; i++) {
            const QiCell *c = &ir->cells[i];
            if (!owners[c->phen] || visible[i] != !pass) continue;
            if (s.variables == VARIABLES || c->domain != QI_SET || strcmp(ir->enums[c->kind].name,"bool") ||
                ir->phens[c->phen].nmodels) {
                s.problem = "unsupported domain, model or finite variable limit";
                break;
            }
            domains[s.variables] = c->mask;
            s.index[i] = s.variables;
            s.order[s.variables] = s.variables;
            s.variables++;
        }
        if (!pass) s.visible = s.variables;
    }
    for (unsigned i = 0; !s.problem && i < ir->nprops; i++) {
        const QiProp *p = &ir->props[i];
        if (owners[p->phen] && !compile_factor(&s,p)) s.problem = "unsupported finite equation or factor budget";
    }
    if (!s.problem) search(&s,domains);
    r->total = r->deterministic = true;
    uint64_t targets = 0;
    for (unsigned x = 0; x < (1u<<r->registers); x++) for (unsigned u = 0; u < (1u<<r->commands); u++) {
        uint64_t set = r->next[x][u];
        targets |= set;
        if (!set) r->total = false;
        if (set & (set-1)) r->deterministic = false;
    }
    targets &= ~r->legal;
    while (targets && !s.problem) if (!terminal(&s,qp_first_bit(&targets)))
        s.problem = "a terminal state needs direct register readings";
    free(visible);
    free(owners);
    free(s.index);
    if (s.problem) qf_diag(f,true,first->decls.v[0]->loc,"%s",s.problem);
    /* All grounded factors read only the one lane's cells. The
     * population replicates this table. Joins run after that barrier. */
    r->independent_lanes=!s.problem;
    return !s.problem;
}
