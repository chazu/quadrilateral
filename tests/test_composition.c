#include "plan_test.h"

static void check_cuts(const QiRelation *r)
{
    const QiComposition *c=r->composition;
    CHECK(!c->joint_reason);
    for (unsigned i=0; i<c->count; i++) {
        const QiPart *part=&c->parts[i];
        CHECK(part->registers && !(part->parents >> (i+1)));
        for (unsigned j=0; j<c->count; j++) {
            for (unsigned x=0; x<=part->registers; x++) if (!(x & ~part->registers))
                for (unsigned y=0; y<=part->registers; y++) if (!(y & ~part->registers)) {
                    unsigned context=0,u=0;
                    bool different=qp_distinguish(r,i,j,x,y,&context,&u);
                    CHECK(different==(part->representative[j][x]!=part->representative[j][y]));
                    if (different) {
                        unsigned one=__builtin_ctzll(r->next[x|context][u]);
                        unsigned two=__builtin_ctzll(r->next[y|context][u]);
                        CHECK((one^two)&c->parts[j].registers);
                    }
                }
        }
    }
    for (unsigned x=0; x<(1u<<r->registers); x++) for (unsigned u=0; u<(1u<<r->commands); u++) {
        unsigned y=0;
        for (unsigned i=0; i<c->count; i++) {
            unsigned message=0;
            for (unsigned j=0; j<c->count; j++) if (c->parts[i].parents&(1u<<j))
                message|=c->parts[j].representative[i][x&c->parts[j].registers];
            y|=__builtin_ctzll(r->next[message][u&c->parts[i].commands]) & c->parts[i].registers;
        }
        CHECK(y==((unsigned)__builtin_ctzll(r->next[x][u]) & c->retained));
        CHECK(r->value[x]==r->value[x&c->retained]);
    }
}

void test_compiled_cuts(void)
{
    QIr *ir=t_fixture("tests/data/observe/coupled.quad");
    if (!ir) return;
    check_cuts(ir->relation);
    const QiComposition *c=ir->relation->composition;
    CHECK(c->count==3 && c->parts[0].classes[1]==2 && c->parts[0].classes[2]==2);
    CHECK(qp_required(ir->relation,1)==11 && qp_required(ir->relation,2)==7);
    CHECK(c->parts[1].depth==QP_PERSISTENT && c->parts[2].depth==2);
    qi_free(ir);
    ir=t_fixture("tests/data/observe/shift.quad");
    if (!ir) return;
    check_cuts(ir->relation);
    CHECK(ir->relation->composition->retained==7);
    qi_free(ir);
    ir=t_fixture("tests/data/observe/feedback.quad");
    if (!ir) return;
    check_cuts(ir->relation);
    CHECK(ir->relation->composition->count==1 && ir->relation->composition->parts[0].registers==3);
    qi_free(ir);
}

void test_group_feedback(void)
{
    QIr *ir=t_fixture("tests/data/observe/feedback.quad");
    if (!ir) return;
    QpMonitor *m=NULL;
    CHECK(!qp_open_with(ir,91,&(QpOptions){.policy=QP_COMPOSED},&m));
    if (!m) { qi_free(ir); return; }
    const QpFrame *f;
    uint32_t lane=0;
    CHECK(!qp_select(m,&(QpSelection){.fields=3,.count=1,.lanes=&lane},&f));
    QpCheckpoint *saved=NULL;
    for (unsigned i=1; i<=120; i++) {
        CHECK(!qp_advance(m,&(QpInput){.time=i},&f));
        uint32_t n;
        const QpRow *rows=qp_view(m,&n);
        CHECK(f->policy==QP_COMPOSED && n==1 && rows[0].tuples==(1u<<(i%2 ? 2 : 1)));
        if (i==31) CHECK(!qp_checkpoint(m,&saved));
    }
    CHECK(!qp_restore(&m,saved,&f) && f->time==31 && f->policy==QP_COMPOSED);
    CHECK(!qp_advance(m,&(QpInput){.time=32},&f));
    CHECK(qp_view(m,NULL)[0].tuples==2);
    qp_forget(saved); qp_close(m); qi_free(ir);
}

void test_group_mixed(void)
{
    QIr *ir=t_fixture("tests/data/observe/coupled.quad");
    if (!ir) return;
    const QiRelation *r=ir->relation;
    QpMonitor *m=NULL;
    CHECK(!qp_open_with(ir,1,&(QpOptions){.policy=QP_COMPOSED},&m));
    if (!m) { qi_free(ir); return; }
    uint8_t *state=malloc(r->lanes);
    memset(state,2,r->lanes);
    uint64_t seed=117;
    uint32_t visible[]={0,37,4095};
    unsigned mixed=0,promotions=0;
    const QpFrame *f;
    for (unsigned t=1; t<=240; t++) {
        if (t%5==1) {
            QpSelection s={.fields=1+t_rand(&seed)%3,.all=t%20==1};
            if (!s.all) { s.lanes=visible; s.count=3; }
            CHECK(!qp_select(m,&s,&f));
        }
        QpOverride patch[4];
        QpInput in={.time=t,.base.command={(t%2)*6,7},.count=4,.overrides=patch};
        for (unsigned j=0; j<4; j++)
            patch[j]=(QpOverride){j*1024+t_rand(&seed)%1024,{{t_rand(&seed)%8,7},{0,0}}};
        for (unsigned i=0,j=0; i<r->lanes; i++) {
            unsigned cmd=j<in.count && patch[j].lane==i ? patch[j++].data.command.value : in.base.command.value;
            bool same=(state[i]&1)==((state[i]>>1)&1);
            state[i]=(cmd>>1) | ((same || (state[i]&4))<<2) | ((same && (cmd&1))<<3);
        }
        CHECK(!qp_advance(m,&in,&f));
        mixed+=f->groups[0] && f->groups[1] && f->groups[2];
        promotions+=f->promoted>0;
        uint32_t n;
        const QpRow *rows=qp_view(m,&n);
        for (unsigned j=0; j<n; j++) {
            unsigned x=state[rows[j].lane], truth=(x>>3) | ((x&4)>>1);
            CHECK(rows[j].tuples==(1u<<(truth&f->fields)));
        }
        uint64_t detail;
        CHECK(!qp_state(m,t,&detail) && detail==(1u<<state[t]));
    }
    CHECK(mixed && promotions);
    free(state);
    qp_close(m);
    qi_free(ir);
}
