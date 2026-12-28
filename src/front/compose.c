#include "front/queries.h"
#include "observe/finite.h"

static unsigned target(const QiRelation *r, unsigned x, unsigned u)
{
    return __builtin_ctzll(r->next[x][u]);
}

static unsigned closure(const QiComposition *c, unsigned mask)
{
    for (unsigned old=0; old!=mask;) {
        old=mask;
        for (unsigned j=0; j<QP_REGISTERS; j++) if (old&(1u<<j)) mask|=c->depends[j];
    }
    return mask;
}

unsigned qp_required(const QiRelation *r, unsigned fields)
{
    const QiComposition *c=r->composition;
    if (!c || c->joint_reason) return (1u<<r->registers)-1;
    unsigned mask=0;
    for (unsigned i=0; i<r->outputs; i++) if (fields & (1u<<i)) mask|=c->uses[i];
    return closure(c,mask);
}

bool qp_distinguish(const QiRelation *r, unsigned sender, unsigned consumer,
                    unsigned left, unsigned right, unsigned *context, unsigned *command)
{
    const QiComposition *c=r->composition;
    if (!c || sender>=c->count || consumer>=c->count || c->joint_reason) return false;
    unsigned from=c->parts[sender].registers, to=c->parts[consumer].registers;
    if ((left|right)&~from) return false;
    for (unsigned x=0; x<(1u<<r->registers); x++) if (!(x&from))
        for (unsigned u=0; u<(1u<<r->commands); u++)
            if ((target(r,x|left,u)^target(r,x|right,u))&to) {
                if (context) *context=x;
                if (command) *command=u;
                return true;
            }
    return false;
}

static void support(const QiRelation *r, QiComposition *c)
{
    for (unsigned x=0; x<(1u<<r->registers); x++) {
        for (unsigned bit=0; bit<r->registers; bit++) {
            unsigned z=x^(1u<<bit), changes=r->value[x]^r->value[z];
            for (unsigned i=0; i<r->outputs; i++)
                if (changes&(1u<<i)) c->uses[i]|=1u<<bit;
            for (unsigned u=0; u<(1u<<r->commands); u++) {
                unsigned effect=target(r,x,u)^target(r,z,u);
                for (unsigned j=0; j<r->registers; j++)
                    if (effect&(1u<<j)) c->depends[j]|=1u<<bit;
            }
        }
        for (unsigned bit=0; bit<r->commands; bit++) for (unsigned u=0; u<(1u<<r->commands); u++) {
            unsigned effect=target(r,x,u)^target(r,x,u^(1u<<bit));
            for (unsigned j=0; j<r->registers; j++)
                if (effect&(1u<<j)) c->drives[j]|=1u<<bit;
        }
    }
    c->retained=qp_required(r,qp_fields(r));
}

/* Mutual reachability over the retained registers gives simultaneous
 * components. Treat a single phenomenon's retained fields as one unit. */
static void connected(const QIr *ir, QiComposition *c)
{
    const QiRelation *r=ir->relation;
    unsigned reach[QP_REGISTERS]={0};
    for (unsigned i=0; i<r->registers; i++) {
        reach[i]=c->depends[i];
        for (unsigned j=0; j<r->registers; j++)
            if (ir->cells[r->reg[i].before.cell].phen==ir->cells[r->reg[j].before.cell].phen)
                reach[i]|=1u<<j;
        reach[i]&=c->retained;
    }
    for (unsigned k=0; k<r->registers; k++) for (unsigned i=0; i<r->registers; i++)
        if (reach[i]&(1u<<k)) reach[i]|=reach[k];
    unsigned rest=c->retained;
    while (rest) {
        unsigned source=0;
        for (unsigned i=0; i<r->registers; i++) if (rest&(1u<<i)) {
            unsigned group=reach[i]&rest;
            bool first=true;
            for (unsigned j=0; j<r->registers; j++)
                if ((group&(1u<<j)) && !(reach[j]&(1u<<i))) first=false;
            if (first) { source=group; break; }
        }
        if (!source) { c->joint_reason="cannot order the coupling"; return; }
        QiPart *p=&c->parts[c->count++];
        p->registers=source;
        p->depth=QP_PERSISTENT;
        for (unsigned i=0; i<r->registers; i++) if (source&(1u<<i)) p->commands|=c->drives[i];
        rest &= ~source;
    }
}

static void messages(const QiRelation *r, QiComposition *c)
{
    for (unsigned i=0; i<c->count; i++) for (unsigned j=0; j<c->count; j++) {
        QiPart *from=&c->parts[i];
        for (unsigned x=0; x<=from->registers; x++) if (!(x & ~from->registers)) {
            unsigned representative=0;
            while (representative<x && ((representative & ~from->registers) ||
                   qp_distinguish(r,i,j,x,representative,NULL,NULL))) representative++;
            from->representative[j][x]=representative;
            if (x==representative) from->classes[j]++;
        }
        if (from->classes[j]>1) c->parts[j].parents|=1u<<i;
    }
}

/* Depth is measured in real transitions of the whole law. The external
 * commands supply one joint history for all parents. */
static void horizons(const QiRelation *r, QiComposition *c)
{
    uint64_t pairs[QP_STATES]={0};
    for (unsigned x=0; x<(1u<<r->registers); x++) pairs[x]=qp_universe(r);
    for (unsigned h=0;;h++) {
        uint64_t next[QP_STATES]={0};
        unsigned differs=0;
        for (unsigned x=0; x<(1u<<r->registers); x++) {
            uint64_t ys=pairs[x];
            while (ys) {
                unsigned y=qp_first_bit(&ys);
                differs|=x^y;
                for (unsigned u=0; u<(1u<<r->commands); u++)
                    next[target(r,x,u)]|=r->next[y][u];
            }
        }
        for (unsigned i=0; i<c->count; i++) if (!(c->parts[i].registers&differs) &&
            c->parts[i].depth==QP_PERSISTENT) c->parts[i].depth=h;
        if (!memcmp(next,pairs,sizeof pairs)) break;
        memcpy(pairs,next,sizeof pairs);
    }
}

void qi_compose(QIr *ir)
{
    QiRelation *r=ir->relation;
    QiComposition *c=qf_alloc(ir->mem,sizeof *c);
    r->composition=c;
    if (!r->total) c->joint_reason="partial transition";
    else if (!r->deterministic) c->joint_reason="shared branch";
    else if (r->readings) c->joint_reason="external readings";
    else if (r->prior & (r->prior-1)) c->joint_reason="uncertain prior";
    else if (!r->proof_budget) c->joint_reason="proof budget";
    if (c->joint_reason) return;
    support(r,c);
    connected(ir,c);
    if (!c->joint_reason) { messages(r,c); horizons(r,c); }
}

void qi_composition_text(Buf *b, const QIr *ir)
{
    const QiRelation *r=ir->relation;
    const QiComposition *c=r->composition;
    if (c->joint_reason) { qf_buf_printf(b,"composition joint: %s\n",c->joint_reason); return; }
    for (unsigned i=0; i<r->registers; i++) if (!(c->retained&(1u<<i)))
        qf_buf_printf(b,"unused register %s\n",r->reg[i].before.name);
    for (unsigned i=0; i<c->count; i++) {
        const QiPart *part=&c->parts[i];
        qf_buf_printf(b,"group %u",i);
        for (unsigned j=0; j<r->registers; j++) if (part->registers & (1u<<j))
            qf_buf_printf(b," %s",ir->cells[r->reg[j].before.cell].path);
        if (part->depth==QP_PERSISTENT) qf_buf_puts(b," replay=persistent");
        else qf_buf_printf(b," replay=%u",part->depth);
        qf_buf_puts(b," reads");
        for (unsigned j=0; j<r->commands; j++) if (part->commands&(1u<<j))
            qf_buf_printf(b," %s",r->command[j].name);
        qf_buf_putc(b,'\n');
        for (unsigned j=0; j<i; j++) if (part->parents&(1u<<j))
            qf_buf_printf(b,"  group %u supplies %u messages to %u\n",j,c->parts[j].classes[i],i);
    }
}
