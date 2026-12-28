#include "plan_test.h"

void test_joint_projection(void)
{
    QIr *ir = t_fixture("tests/data/observe/joint.quad");
    if (!ir) return;
    const QiRelation *r = ir->relation;
    CHECK(r && r->rows == 16 && r->total && !r->deterministic);
    for (unsigned before = 0; before < 16; before++)
        for (unsigned after = 0; after < 16; after++)
            for (unsigned k = 0; k < 3; k++) for (unsigned fields = 0; fields < 4; fields++) {
                QpEvidence e = {.command={k==1,k!=2}};
                QpProjection got, expect = {0};
                for (unsigned x = 0; x < 4; x++) for (unsigned y = 0; y < 4; y++) {
                    if (!(before & (1u<<x)) || !(after & (1u<<y))) continue;
                    unsigned u = (y&1) ^ (y>>1);
                    if (k != 2 && u != k) continue;
                    expect.count++;
                    expect.before |= 1u<<x;
                    expect.after |= 1u<<y;
                    expect.commands |= 1u<<u;
                    expect.answers |= 1u<<(y&fields);
                }
                CHECK(qp_project(r,before,e,after,fields,&got) == QW_OK);
                CHECK(got.before == expect.before && got.after == expect.after);
                CHECK(got.commands == expect.commands && got.count == expect.count);
                CHECK(got.answers == expect.answers);
            }
    qi_free(ir);

    ir = t_fixture("tests/data/observe/impossible.quad");
    if (!ir) return;
    QWorld *w = NULL;
    CHECK(qi_instantiate(ir, 3, NULL, &w, NULL) == QW_OK && qw_run(w, 0) == QW_OK);
    CHECK(qw_get_set(w, "odd.a") == 3);
    QpProjection empty;
    CHECK(qp_project(ir->relation,3,(QpEvidence){0},3,1,&empty) == QW_OK);
    CHECK(!empty.count && !empty.answers && !empty.commands);
    qw_free(w);
    qi_free(ir);
}
