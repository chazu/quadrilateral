#include "plan_test.h"
#include "quad/authority.h"

void test_authority_strategy(void)
{
    QiRelation law={.registers=2,.commands=1};
    QiAuthority proof;
    unsigned winning=0;
    for (unsigned code=0; code<(1u<<18); code++) {
        for (unsigned i=0; i<6; i++) law.next[i/2][i%2]=(code>>(i*3))&7;
        unsigned region=0;
        for (unsigned mask=1; mask<8; mask++) {
            bool closed=true;
            for (unsigned x=0; x<3; x++) if (mask&(1u<<x)) {
                if (!(law.next[x][0]&mask) || !(law.next[x][1]&mask)) closed=false;
            }
            if (closed) region|=mask;
        }
        CHECK(!qa_strategy(&law,3,&proof));
        CHECK(proof.winning==region);
        for (unsigned i=0; i<3; i++) {
            if (region&(1u<<i)) {
                winning++;
                for (unsigned u=0; u<2; u++) CHECK((1u<<proof.choice[i][u])&region&law.next[i][u]);
            } else {
                unsigned targets=law.next[i][proof.defeating[i]];
                CHECK(proof.removed[i]>0);
                for (unsigned y=0; y<3; y++) if (targets&(1u<<y))
                    CHECK(proof.removed[y] && proof.removed[y]<proof.removed[i]);
            }
        }
    }
    CHECK(winning==499107);
    QIr *ir=t_fixture("tests/data/observe/guess.quad");
    if (!ir) return;
    const QiRelation *r=ir->relation;
    CHECK(r->authority && !r->authority->winning && r->authority->removed[2]==2);
    CHECK(qa_choose(r,2,1,NULL,NULL)==QW_EINAPPLICABLE);
    for (unsigned word=0; word<4096; word++) {
        uint64_t states=r->prior;
        for (unsigned i=0; i<12; i++) {
            QpProjection v;
            QpEvidence command={.command={(word>>i)&1,1}};
            CHECK(!qp_project(r,states,command,15,1,&v) && v.after);
            states=v.after;
        }
    }
    CHECK(!qa_strategy(r,1,&proof) && (proof.winning&r->prior));
    CHECK(qa_strategy(r,0,&proof)==QW_ETYPE);
    qi_free(ir);
    ir=t_fixture("tests/data/observe/authority.quad");
    if (!ir) return;
    unsigned choice;
    uint64_t permitted;
    CHECK(!qa_choose(ir->relation,2,0,&permitted,&choice) && choice==2 && permitted==4);
    CHECK(ir->relation->next[2][0]==5);
    qi_free(ir);
}
