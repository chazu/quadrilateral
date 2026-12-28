#include "plan_test.h"
#include "quad/fidelity.h"

static void equal_state(const QIr *ir, QpMonitor *m, QpMonitor *ref, const QpFrame *a, const QpFrame *b)
{
    CHECK(a->time==b->time && a->step==b->step && a->revision==b->revision && a->lineage==b->lineage);
    CHECK(a->count==b->count && a->fields==b->fields);
    for (unsigned i=0; i<a->count && i<b->count; i++) {
        QpDelta x=a->changes[i], y=b->changes[i];
        CHECK(x.lane==y.lane && x.add==y.add && x.remove==y.remove);
    }
    for (unsigned lane=0; lane<ir->relation->lanes; lane++) {
        uint64_t x,y;
        CHECK(!qp_state(m,lane,&x) && !qp_state(ref,lane,&y) && x==y);
    }
}

void test_shared_states(void)
{
    QIr *ir=t_fixture("tests/data/observe/shift.quad");
    if (!ir) return;
    unsigned n=ir->relation->lanes;
    for (unsigned workers=1; workers<=4; workers++) {
        QpMonitor *m=NULL,*ref=qp_open(ir,3);
        QpOptions opt={.policy=workers%2 ? QP_AUTO : QP_INCREMENTAL,.workers=workers};
        CHECK(!qp_open_with(ir,3,&opt,&m));
        const QpFrame *a,*b;
        QpSelection sel={.fields=3,.all=true};
        CHECK(!qp_select(m,&sel,&a) && !qp_select(ref,&sel,&b));
        QpCheckpoint *mark=NULL,*control=NULL;
        uint64_t seed=735;
        for (unsigned t=1; t<=140; t++) {
            QpOverride changes[1024];
            QpInput in={.time=t,.overrides=changes,.base.command={t/9%2,1}};
            for (unsigned i=0; i<n; i++) if (t==137 || t_rand(&seed)%90==0)
                changes[in.count++]=(QpOverride){i,{{t_rand(&seed)%2,1},{0}}};
            if (t==62 || t==139) in.base.command=(QpBits){0};
            if (t==64) {
                CHECK(!qp_restore(&m,mark,&a) && !qp_restore(&ref,control,&b));
                equal_state(ir,m,ref,a,b);
            }
            if (t==42 || t==134) {
                sel.fields=sel.fields==3 ? 1:3;
                CHECK(!qp_select(m,&sel,&a) && !qp_select(ref,&sel,&b));
                equal_state(ir,m,ref,a,b);
            }
            CHECK(!qp_advance(m,&in,&a) && !qp_advance(ref,&in,&b));
            equal_state(ir,m,ref,a,b);
            if (t<62 || (t>=64 && t<137)) {
                CHECK(a->work<n/4 && qp_storage(m).live<n);
            } else CHECK(qp_storage(m).live>=n*sizeof(uint64_t));
            if (t==61) CHECK(!qp_checkpoint(m,&mark) && !qp_checkpoint(ref,&control));
        }
        qp_forget(mark);
        qp_forget(control);
        qp_close(m);
        qp_close(ref);
    }
    qi_free(ir);
}

void test_replay_reserve(void)
{
    QIr *ir=t_fixture("tests/data/observe/checked.quad");
    if (!ir) return;
    const QiRelation *r=ir->relation;
    uint64_t bound=qp_reserve(r);
    CHECK(bound!=UINT64_MAX && bound>(uint64_t)r->lanes*r->recovery.predictive);
    QpMonitor *m=NULL;
    QpOptions options={.promotion_limit=bound-1,.policy=QP_DEFERRED};
    CHECK(qp_open_with(ir,1,&options,&m)==QW_EINAPPLICABLE && !m);
    options.policy=QP_AUTO;
    CHECK(!qp_open_with(ir,1,&options,&m));
    CHECK(qp_storage(m).live);
    const QpFrame *f;
    for (unsigned i=1; i<=8; i++) {
        QpInput in={.time=i,.base={{1,1},{i%2,1}}};
        CHECK(!qp_advance(m,&in,&f) && !f->promoted && !strcmp(f->reason,"promotion-budget"));
    }
    qp_close(m);
    options.promotion_limit=bound;
    CHECK(!qp_open_with(ir,1,&options,&m));
    for (unsigned i=1; i<=8; i++) {
        QpInput in={.time=i,.base={{1,1},{i%2,1}}};
        CHECK(!qp_advance(m,&in,&f) && !qp_storage(m).live);
    }
    CHECK(!qp_select(m,&(QpSelection){.all=true,.fields=1},&f) && f->work<=bound);
    qp_close(m);
    qi_free(ir);
    ir=t_fixture("tests/data/observe/models.quad");
    if (!ir) return;
    options=(QpOptions){.promotion_limit=1,.policy=QP_FIDELITY};
    CHECK(!qp_open_with(ir,1,&options,&m));
    CHECK(qp_switch(m,"thin",&f)==QW_EINAPPLICABLE && !strcmp(qp_active(m)->name,"full"));
    qp_close(m);
    qi_free(ir);
}
