#include "test.h"
#include "quad/plan.h"
#include <stdlib.h>
#include <string.h>

static bool visit_event(const QpEvent *e, void *context)
{
    QpHistory *copy = context;
    CHECK(e->lane == 0 && e->step == 1 + qp_steps(copy));
    QpInput in = {.time=e->after, .base=e->data};
    CHECK(qp_append(copy,&in) == QW_OK);
    return true;
}

void test_evidence_history(void)
{
    const char *src =
        "#R:#Phenomenon & {x:bool,y:bool,u:bool,law:.y == .u}\n"
        "r:#R\nset:#Population & {lanes:131,history:5}\n"
        "x:#Register & {before:\"r.x\",after:\"r.y\",initial:false}\n"
        "input:#Command & {path:\"r.u\", source:\"user\"}\n"
        "sample:#Reading & {path:\"r.x\", source:\"sensor\"}\n"
        "seen:#Observe & {path:\"r.x\"}\n";
    const char *file = "history.quad";
    QIr *ir = qi_compile(&file,&src,1,NULL,NULL);
    CHECK(ir && ir->relation && ir->relation->prior == 1);
    if (!ir || !ir->relation) { qi_free(ir); return; }
    QpHistory *h = qp_history_new(ir->relation), *copy = qp_history_new(ir->relation);
    CHECK(h && copy);
    for (unsigned i = 1; i <= 5; i++) {
        QpInput in = {.time=i*i,.base={{0,i%2},{i==4,i>=3}}};
        CHECK(qp_append(h,&in) == QW_OK);
        CHECK(qp_append(h,&in) == QW_ETIME && qp_steps(h) == i);
    }
    CHECK(qp_between(h,0,0,25,visit_event,copy) == QW_OK && qp_steps(copy) == 5);
    for (unsigned i = 1; i <= 5; i++) {
        QpEvent x,y;
        CHECK(qp_event(h,i,0,&x) == QW_OK && qp_event(copy,i,0,&y) == QW_OK);
        CHECK(x.before == (i-1)*(i-1) && x.after == i*i && x.before == y.before && x.after == y.after);
        CHECK(!memcmp(&x.data,&y.data,sizeof x.data));
        CHECK(x.data.command.known == i%2 && x.data.reading.known == (i>=3));
    }
    QpInput bad = {.time=26,.base={{1,0},{0,0}}};
    CHECK(qp_append(h,&bad) == QW_ETYPE && qp_first(h) == 1);
    CHECK(qp_append(h,&(QpInput){.time=28}) == QW_OK && qp_first(h) == 2);
    CHECK(qp_between(h,0,0,25,visit_event,copy) == QW_ETIME);
    qp_history_free(h); qp_history_free(copy);
    qi_free(ir);
}

void test_evidence_packing(void)
{
    uint64_t seed = 132;
    for (unsigned c = 0; c <= 3; c++) for (unsigned r = 0; r <= 3; r++) {
        QiRelation law = {.commands=c, .readings=r, .lanes=131, .history=3};
        QpHistory *h = qp_history_new(&law);
        CHECK(h != NULL);
        size_t empty = qp_history_bytes(h);
        for (unsigned t = 1; t <= 21; t++) {
            QpOverride changes[131];
            QpInput input = {.time=t, .count=t%3==0 ? 131 : t%3, .overrides=changes};
            for (unsigned i = 0; i < input.count; i++) {
                uint8_t a = t_rand(&seed) % (1u<<c), b = t_rand(&seed) % (1u<<r);
                changes[i] = (QpOverride){i,{{t_rand(&seed)&a,a},{t_rand(&seed)&b,b}}};
            }
            CHECK(qp_append(h,&input) == QW_OK);
            for (unsigned i = 0; i < law.lanes; i++) {
                QpEvent out;
                CHECK(qp_event(h,t,i,&out) == QW_OK);
                QpEvidence expected = i<input.count ? changes[i].data : input.base;
                CHECK(!memcmp(&out.data,&expected,sizeof expected));
            }
            CHECK(qp_history_bytes(h) <= empty+131*2+3*sizeof(QpOverride));
        }
        qp_history_free(h);
    }
}
