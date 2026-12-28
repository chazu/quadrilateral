#include "plan_test.h"

static void same_frame(const QpFrame *x, const QpFrame *y)
{
    CHECK(x && y && x->subscription==y->subscription && x->step==y->step && x->revision==y->revision);
    if (!x || !y) return;
    CHECK(x->fields==y->fields && x->previous==y->previous && x->time==y->time && x->count==y->count);
    for (unsigned i=0; i<x->count && i<y->count; i++)
        CHECK(x->changes[i].lane==y->changes[i].lane && x->changes[i].remove==y->changes[i].remove &&
              x->changes[i].add==y->changes[i].add);
}

static void trial(bool moving)
{
    QIr *ir=t_fixture("tests/data/observe/shift.quad");
    if (!ir) return;
    QpOptions options={.policy=QP_DEFERRED};
    QpMonitor *single[2]={NULL,NULL};
    QpReplica *view[2]={NULL,NULL};
    QpFamily *family=NULL;
    CHECK(qp_family_open(ir,&options,&family)==QW_OK);
    for (unsigned j=0; j<2; j++) {
        CHECK(!qp_open_with(ir,j+1,&options,&single[j]));
        view[j]=qp_replica(ir->relation,j+1);
    }
    uint64_t replays=0,work=0;
    size_t peak=0;
    for (unsigned t=0; t<128; t++) {
        if (!t || (moving && t%8==0)) {
            for (unsigned j=0; j<2; j++) {
                unsigned pos=moving ? (t*5+(j && t%24 ? 0 : j*20))%960 : 20;
                uint32_t lanes[8];
                for (unsigned i=0; i<8; i++) lanes[i]=pos+i;
                QpSelection v={.fields=j+1,.count=8,.lanes=lanes};
                const QpFrame *f;
                CHECK(!qp_select(single[j],&v,&f) && !qp_family_select(family,j+1,&v));
                same_frame(qp_delivery(family,j+1),f);
                CHECK(!qp_apply(view[j],qp_delivery(family,j+1)));
                replays+=f->restored;
                work+=f->work;
            }
        }
        QpOverride patch={t*5,{{!(t%2),1},{0,0}}};
        QpInput in={.time=t+1,.base.command={t%2,1},.count=1,.overrides=&patch};
        CHECK(!qp_family_advance(family,&in));
        size_t bytes=0;
        for (unsigned j=0; j<2; j++) {
            const QpFrame *f;
            CHECK(!qp_advance(single[j],&in,&f));
            same_frame(qp_delivery(family,j+1),f);
            CHECK(!qp_apply(view[j],qp_delivery(family,j+1)));
            replays+=f->restored;
            work+=f->work;
            bytes+=qp_memory(single[j]);
        }
        if (bytes>peak) peak=bytes;
    }
    QpSharedCost c=qp_family_cost(family);
    CHECK(c.requested==2048 && c.unique==(moving ? 1408u : 1024u));
    CHECK(c.replays<replays && c.retained<=c.peak && peak);
    if (getenv("QUAD_MEASURE_SHARED")) printf("readers %s: requested=%llu unique=%llu shared_replay=%llu independent_replay=%llu shared_work=%llu independent_work=%llu shared_peak=%zu independent_peak=%zu\n",
        moving?"moving":"stationary",(unsigned long long)c.requested,(unsigned long long)c.unique,
        (unsigned long long)c.replays,(unsigned long long)replays,(unsigned long long)c.work,(unsigned long long)work,c.peak,peak);
    CHECK(qp_family_detach(family,1)==QW_ELIFE);
    CHECK(!qp_family_select(family,1,&(QpSelection){.fields=1}));
    CHECK(!qp_apply(view[0],qp_delivery(family,1)) && !qp_family_detach(family,1));
    CHECK(qp_family_select(family,1,&(QpSelection){.fields=1})==QW_ENAME);
    CHECK(!qp_family_select(family,3,&(QpSelection){.fields=3,.all=true}));
    QpReplica *late=qp_replica(ir->relation,3);
    CHECK(qp_apply(late,qp_delivery(family,3))==QW_OK);
    CHECK(qp_tuples(late,1023)==8);
    CHECK(!qp_family_advance(family,&(QpInput){.time=129,.base.command={0,1}}));
    const QpFrame *last;
    CHECK(!qp_advance(single[1],&(QpInput){.time=129,.base.command={0,1}},&last));
    same_frame(qp_delivery(family,2),last);
    qp_release(late);
    for (unsigned j=0; j<2; j++) { qp_close(single[j]); qp_release(view[j]); }
    qp_family_close(family);
    qi_free(ir);
}

void test_observe_family(void)
{
    trial(false);
    trial(true);
}
