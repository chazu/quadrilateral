#include "plan_bench.h"

/* All scale fixtures are total deterministic Boolean laws of at most
 * 16 cells. Enumerate complete assignments independently of the
 * compiler's factor search. Bind the resulting truth table once. */
struct Oracle {
    uint8_t next[QP_STATES][QP_INPUTS], answers[QP_STATES], readings[QP_STATES];
    uint8_t *x;
    unsigned fields, count;
    bool all;
    const unsigned *lanes;
};

static unsigned bit(unsigned row, unsigned i) { return (row>>i)&1; }

static bool allowed(const QIr *ir, unsigned row)
{
    for (unsigned j=0; j<ir->ncells; j++)
        if (!(ir->cells[j].mask&(1u<<bit(row,j)))) return false;
    for (unsigned j=0; j<ir->nprops; j++) {
        const QiProp *p=ir->props+j;
        unsigned z=bit(row,p->cell[0]), x=bit(row,p->cell[1]);
        unsigned y=p->cell[2]!=QI_NONE ? bit(row,p->cell[2]) : 0;
        switch (p->op) {
        case QI_EQUAL: if (z!=x) return false; break;
        case QI_AND: if (z!=(x&&y)) return false; break;
        case QI_OR: if (z!=(x||y)) return false; break;
        case QI_NOT: if (z==x) return false; break;
        default: REQUIRE(false);
        }
    }
    return true;
}

Oracle *ground(const QIr *ir)
{
    const QiRelation *r=ir->relation;
    REQUIRE(ir->ncells<=16 && r->deterministic && r->total && __builtin_popcountll(r->prior)==1);
    for (unsigned j=0; j<ir->ncells; j++) REQUIRE(ir->cells[j].domain==QI_SET);
    Oracle *o=calloc(1,sizeof *o);
    REQUIRE(o);
    o->x=malloc(r->lanes);
    REQUIRE(o->x);
    memset(o->x,__builtin_ctzll(r->prior),r->lanes);
    memset(o->next,255,sizeof o->next);
    for (unsigned row=0; row<(1u<<ir->ncells); row++) if (allowed(ir,row)) {
        unsigned x=0,y=0,u=0,v=0,s=0;
        for (unsigned j=0; j<r->registers; j++) {
            x|=bit(row,r->reg[j].before.cell)<<j;
            y|=bit(row,r->reg[j].after)<<j;
        }
        for (unsigned j=0; j<r->commands; j++) u|=bit(row,r->command[j].cell)<<j;
        for (unsigned j=0; j<r->readings; j++) s|=bit(row,r->reading[j].cell)<<j;
        for (unsigned j=0; j<r->outputs; j++) v|=bit(row,ir->observations[r->field[j]].cell)<<j;
        REQUIRE(r->next[x][u]==(UINT64_C(1)<<y) && r->value[x]==v && r->sensor[x]==s);
        o->next[x][u]=y;
        o->answers[x]=v;
        o->readings[x]=s;
    }
    for (unsigned x=0; x<(1u<<r->registers); x++) for (unsigned u=0; u<(1u<<r->commands); u++)
        REQUIRE(o->next[x][u]!=255);
    return o;
}

void ground_free(Oracle *o) { free(o->x); free(o); }

void ground_step(Oracle *o, const QiRelation *r, const Action *a)
{
    if (!a->in.time) {
        o->all=a->select.all;
        o->lanes=a->select.lanes;
        o->fields=a->select.fields;
        o->count=o->all ? r->lanes : a->select.count;
        return;
    }
    const QpInput *in=&a->in;
    unsigned j=0;
    for (unsigned i=0; i<r->lanes; i++) {
        QpEvidence e=j<in->count && in->overrides[j].lane==i ? in->overrides[j++].data : in->base;
        REQUIRE(e.command.known==(1u<<r->commands)-1);
        o->x[i]=o->next[o->x[i]][e.command.value];
        REQUIRE((o->readings[o->x[i]]&e.reading.known)==e.reading.value);
    }
}

void ground_check(const Oracle *o, const QiRelation *r, const QpMonitor *m, bool control, bool damage)
{
    uint32_t n;
    const QpRow *v=qp_view(m,&n);
    REQUIRE(n==o->count);
    for (unsigned i=0; i<n; i++) {
        unsigned lane=o->all ? i : o->lanes[i];
        uint64_t answer=UINT64_C(1)<<(o->answers[o->x[lane]]&o->fields);
        if (damage && !i) answer^=1;
        REQUIRE(v[i].lane==lane && v[i].tuples==answer);
    }
    if (control || qp_active(m)) for (unsigned i=0; i<r->lanes; i++) {
        uint64_t states=0;
        REQUIRE(!qp_state(m,i,&states) && states==(UINT64_C(1)<<o->x[i]));
    }
}
