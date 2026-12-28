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
