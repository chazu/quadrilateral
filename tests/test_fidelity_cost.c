#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#include "plan_test.h"
#include "quad/fidelity.h"
#include <time.h>

static uint64_t now(void)
{
    struct timespec t;
#ifdef CLOCK_MONOTONIC_RAW
    clock_gettime(CLOCK_MONOTONIC_RAW,&t);
#else
    clock_gettime(CLOCK_MONOTONIC,&t);
#endif
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}

static void measure(const QIr *ir, bool dense)
{
    const QpPolicy methods[]={QP_CONTINUOUS,QP_FIDELITY,QP_AUTO};
    QpMonitor *m[3]={0};
    uint64_t work[3]={0},elapsed[3]={0},slowest[3]={0},promotions[3]={0};
    size_t peak[3]={0},steady[3]={0},transient[3]={0};
    for (unsigned j=0; j<3; j++)
        CHECK(!qp_open_with(ir,1,&(QpOptions){.policy=methods[j]},m+j));
    uint32_t lanes[]={0,1,1023};
    uint64_t seed=143;
    for (unsigned t=0; t<192; t++) {
        QpOverride patch[512];
        unsigned drive=t_rand(&seed)%2;
        QpInput in={.time=t+1,.base.command={drive,1},.overrides=patch,.count=dense ? 512:1};
        for (unsigned i=0; i<in.count; i++) patch[i]=(QpOverride){dense ? 2*i+1 : 73,{{!drive,1},{0,0}}};
        QpSelection sel={.fields=t%4==3 ? 15 : t%4==2 ? 4 : 1,.lanes=lanes,.count=3};
        for (unsigned step=0; step<2; step++) {
            const QpFrame *frame[3]={0};
            for (unsigned j=0; j<3; j++) {
                unsigned i=(j+t)%3;
                uint64_t start=now();
                QwStatus st=step ? qp_advance(m[i],&in,frame+i) : qp_select(m[i],&sel,frame+i);
                uint64_t cost=now()-start;
                CHECK(!st);
                if (st) continue;
                elapsed[i]+=cost;
                work[i]+=frame[i]->work;
                size_t held=qp_memory(m[i]);
                if (held>peak[i]) peak[i]=held;
                if (step && t%4==1) steady[i]=qp_storage(m[i]).live;
                if (frame[i]->switch_bytes>transient[i]) transient[i]=frame[i]->switch_bytes;
                if (frame[i]->promoted) {
                    promotions[i]++;
                    if (cost>slowest[i]) slowest[i]=cost;
                }
            }
            for (unsigned lane=0; lane<ir->relation->lanes; lane++) {
                uint64_t x=0;
                CHECK(!qp_state(m[0],lane,&x));
                for (unsigned i=1; i<3; i++) {
                    uint64_t y=0;
                    CHECK(!qp_state(m[i],lane,&y) && x==y);
                }
            }
            for (unsigned i=1; i<3; i++) {
                CHECK(frame[0]->count==frame[i]->count);
                for (unsigned j=0; j<frame[0]->count && j<frame[i]->count; j++) {
                    QpDelta x=frame[0]->changes[j],y=frame[i]->changes[j];
                    CHECK(x.lane==y.lane && x.remove==y.remove && x.add==y.add);
                }
            }
        }
    }
    CHECK(promotions[2] && steady[2]<steady[1] && steady[1]<steady[0]);
    for (unsigned i=0; i<3; i++) {
        if (getenv("QUAD_MEASURE_FIDELITY"))
            printf("fidelity %s %s work=%llu steady=%zu retained=%zu switching=%zu promotions=%llu mean_us=%.3f max_promotion_us=%.3f\n",
                   dense ? "dense":"sparse",qp_policy_name(methods[i]),(unsigned long long)work[i],
                   steady[i],peak[i],transient[i],(unsigned long long)promotions[i],elapsed[i]/384000.,slowest[i]/1000.);
        qp_close(m[i]);
    }
}

void test_fidelity_cost(void)
{
    QIr *ir=t_fixture("tests/data/observe/fidelity.quad");
    if (!ir) return;
    measure(ir,false);
    measure(ir,true);
    QpMonitor *m;
    const QpFrame *f;
    CHECK(!qp_open_with(ir,1,&(QpOptions){.policy=QP_AUTO},&m));
    CHECK(!qp_select(m,&(QpSelection){.fields=1,.all=true},&f));
    CHECK(!qp_advance(m,&(QpInput){.time=1},&f) && f->policy==QP_CONTINUOUS);
    uint64_t x;
    CHECK(!qp_state(m,0,&x) && __builtin_popcountll(x)==2);
    QpCheckpoint *mark=NULL;
    CHECK(!qp_checkpoint(m,&mark));
    CHECK(!qp_advance(m,&(QpInput){.time=2,.base.command={0,1}},&f));
    CHECK(!qp_restore(&m,mark,&f) && !qp_active(m) && f->time==1);
    uint64_t recovered=0;
    CHECK(!qp_state(m,0,&recovered) && x==recovered);
    qp_forget(mark);
    qp_close(m); qi_free(ir);
}
