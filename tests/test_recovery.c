#include "plan_test.h"
#include "front/queries.h"

static uint64_t follow_word(const QiRelation *r, uint64_t states, QpWord word)
{
    for (unsigned i=0; i<word.count; i++) {
        QpProjection projection;
        CHECK(qp_project(r,states,word.events[i],UINT64_MAX,(1u<<r->outputs)-1,&projection)==QW_OK);
        states=projection.after;
    }
    return states;
}

static void example(const QiRelation *r)
{
    const QpWitness *w=r->recovery.witness;
    uint32_t depth=r->recovery.predictive;
    if (!depth || depth==QP_UNKNOWN) { CHECK(!w); return; }
    CHECK(w && w->repeat==(depth==QP_PERSISTENT));
    if (!w) return;
    if (!w->repeat) CHECK(w->common.count+1==depth);
    else CHECK(w->common.count);
    uint64_t l=follow_word(r,r->prior,w->left), h=follow_word(r,r->prior,w->right);
    for (unsigned round=0; round<(w->repeat ? 3u : 1u); round++) {
        uint64_t x=follow_word(r,l,w->common), y=follow_word(r,h,w->common);
        CHECK(x && y);
        if (w->repeat) CHECK((x==l && y==h) || (x==h && y==l));
        l=x; h=y;
        x=follow_word(r,x,w->probe);
        y=follow_word(r,y,w->probe);
        CHECK(qp_answers(r,x,63)!=qp_answers(r,y,63));
    }
}

/* Small independent decoder. Try every omitted or supplied input bit
 * and sensor bit. A response test explores the two nonempty replies
 * and the singleton pair of possibilities, plus a rejection. */
static unsigned post(const QiRelation *r, unsigned set, unsigned u, unsigned reading)
{
    unsigned fresh=0;
    for (unsigned x=0; x<2; x++) if (set&(1u<<x)) {
        for (unsigned c=0; c<2; c++) if (u==2 || c==u) {
            for (unsigned y=0; y<2; y++)
                if ((r->next[x][c]&(1u<<y)) && (reading==2 || reading==r->sensor[y])) fresh|=1u<<y;
        }
    }
    return fresh;
}

static unsigned answers(const QiRelation *r, unsigned set)
{
    return (set&1 ? 1u<<r->value[0] : 0) | (set&2 ? 1u<<r->value[1] : 0);
}

static void oracle(QiRelation *r)
{
    unsigned reachable=1u<<r->prior;
    bool distinct[4][4]={0};
    for (unsigned i=0; i<4; i++) for (unsigned j=0; j<4; j++) distinct[i][j]=answers(r,i)!=answers(r,j);
    for (unsigned trial=0; trial<4; trial++)
        for (unsigned u=0; u<3; u++) for (unsigned v=r->readings ? 0:2; v<3; v++)
            for (unsigned i=1; i<4; i++) {
                unsigned after=post(r,i,u,v);
                if ((reachable&(1u<<i)) && after) reachable|=1u<<after;
                for (unsigned j=1; j<4; j++) distinct[i][j]|=distinct[after][post(r,j,u,v)];
            }
    /* A family of groups, one group of endpoint sets per suffix.
     * Three possible nonempty endpoint sets fit in a four-bit mask. */
    unsigned families=1u<<reachable;
    unsigned phys=1u<<3, blind=1u<<3;
    unsigned predictive=QP_PERSISTENT, exact=QP_PERSISTENT, joint=QP_PERSISTENT;
    unsigned state=QP_PERSISTENT, plain=QP_PERSISTENT;
    for (unsigned h=0; h<=4; h++) {
        bool different=false, conflict=false, mismatch=false;
        for (unsigned g=0; g<16; g++) if (families&(1u<<g)) {
            for (unsigned i=1; i<4; i++) if (g&(1u<<i))
                for (unsigned j=i+1; j<4; j++) if (g&(1u<<j)) {
                    different=true;
                    conflict|=distinct[i][j];
                    mismatch|=answers(r,i)!=answers(r,j);
                }
        }
        if (!different && exact>h) exact=h;
        if (!conflict && predictive>h) predictive=h;
        if (!mismatch && joint>h) joint=h;
        if (!(phys&8) && state>h) state=h;
        if (!(blind&8) && plain>h) plain=h;
        unsigned f=0,p=0,b=0;
        for (unsigned u=0; u<2; u++) {
            for (unsigned i=1; i<4; i++) if (blind&(1u<<i)) b|=1u<<post(r,i,u,2);
            for (unsigned v=0; v<(1u<<r->readings); v++) {
                for (unsigned i=1; i<4; i++) if (phys&(1u<<i)) p|=1u<<post(r,i,u,v);
                for (unsigned g=0; g<16; g++) if (families&(1u<<g)) {
                    unsigned next=0;
                    for (unsigned i=1; i<4; i++) if (g&(1u<<i)) {
                        unsigned y=post(r,i,u,v);
                        if (y) next|=1u<<y;
                    }
                    f|=1u<<next;
                }
            }
        }
        families=f; phys=p; blind=b;
    }
    CHECK(r->recovery.command_state==plain && r->recovery.evidence_state==state);
    CHECK(r->recovery.predictive==predictive && r->recovery.exact_set==exact);
    CHECK(r->recovery.fields[1]==joint);
    example(r);
}

void test_recovery_bounds(void)
{
    unsigned tested=0;
    for (unsigned law=0; law<81; law++) for (unsigned seed=1; seed<=3; seed++)
        for (unsigned v=0; v<4; v++) for (unsigned sensor=0; sensor<=4; sensor++) {
            QiRelation r={.registers=1,.outputs=1,.commands=1,.readings=sensor!=0,.legal=3,
                          .prior=seed,.proof_budget=4,.value={v&1,v>>1}};
            if (sensor) { r.sensor[0]=(sensor-1)&1; r.sensor[1]=(sensor-1)>>1; }
            unsigned word=law;
            for (unsigned i=0; i<4; i++) { r.next[i/2][i%2]=1+word%3; word/=3; }
            QIr ir={.relation=&r,.mem=qf_arena_new()};
            qi_recovery(&ir);
            oracle(&r);
            qf_arena_free(ir.mem);
            tested++;
        }
    CHECK(tested==4860);
    QIr *ir=t_program(
        "#Shift:#Phenomenon & {a:bool,b:bool,c:bool,u:bool,next:bool,law:.next == .u}\n"
        "s:#Shift\n"
        "a:#Register & {before:\"s.a\",after:\"s.b\",initial:false}\n"
        "b:#Register & {before:\"s.b\",after:\"s.c\",initial:false}\n"
        "c:#Register & {before:\"s.c\",after:\"s.next\",initial:false}\n"
        "u:#Command & {path:\"s.u\"}\n"
        "old:#Observe & {path:\"s.a\"}\n");
    if (ir) {
        const QpRecovery *p=&ir->relation->recovery;
        CHECK(p->command_state==3 && p->predictive==3 && p->exact_set==3);
        example(ir->relation);
        qi_free(ir);
    }
}
