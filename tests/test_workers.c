#include "plan_test.h"
#include "quad/fidelity.h"
#include "observe/monitor.h"
#include <pthread.h>

static void compare(const QpFrame *a, const QpFrame *b)
{
    CHECK(a->revision==b->revision && a->time==b->time && a->step==b->step);
    CHECK(a->fields==b->fields && a->old_fields==b->old_fields && a->count==b->count);
    for (unsigned j=0; j<a->count && j<b->count; j++) {
        QpDelta x=a->changes[j],y=b->changes[j];
        CHECK(x.lane==y.lane && x.remove==y.remove && x.add==y.add);
    }
}

static void check_retry(const QIr *ir, unsigned n, QpPolicy policy)
{
    QpMonitor *m=NULL,*ref=qp_open(ir,19);
    QpOptions opt={.policy=policy,.workers=n};
    CHECK(ref && !qp_open_with(ir,19,&opt,&m));
    if (!m || !ref) { qp_close(ref); qp_close(m); return; }
    CHECK(qp_workers(m)==n && !!qp_storage(m).workers==(n>1));
    QpReplica *reader=qp_replica(ir->relation,19);
    const QpFrame *a=NULL,*b=NULL;
    unsigned maximum=0;
    uint64_t seed=1729;
    for (unsigned t=0; t<64; t++) {
        if (!(t%2)) {
            uint32_t lanes[]={0,31,43,65,98,130};
            QpSelection v={.fields=1,.all=t%4==0,.lanes=lanes,.count=t%4 ? 6 : 0};
            CHECK(!qp_select(m,&v,&a) && !qp_select(ref,&v,&b));
            compare(a,b);
            CHECK(!qp_apply(reader,a));
        }
        QpOverride patch[131];
        unsigned value=t%2;
        QpInput in={.time=t+1,.base={{value,1},{value,1}},.overrides=patch};
        for (unsigned i=0; i<131; i++) {
            if (i!=130 && t%3 && t_rand(&seed)%16) continue;
            unsigned x=t_rand(&seed)%2;
            patch[in.count++]=(QpOverride){i,{{x,1},{x,1}}};
        }
        uint64_t revision=a->revision;
        size_t bytes=qp_memory(m);
        patch[in.count-1].data.reading.value^=1;
        CHECK(qp_advance(m,&in,&a)==QW_ECONTRADICTION);
        CHECK(a->revision==revision && qp_steps(qp_history(m))==t && qp_memory(m)==bytes);
        for (unsigned i=0; i<131; i++) {
            uint64_t x=0,y=0;
            CHECK(!qp_state(m,i,&x) && !qp_state(ref,i,&y) && x==y);
        }
        patch[in.count-1].data.reading.value^=1;
        CHECK(!qp_advance(m,&in,&a) && !qp_advance(ref,&in,&b));
        if (a->partitions>maximum) maximum=a->partitions;
        compare(a,b);
        CHECK(!qp_apply(reader,a));
        unsigned length;
        const QpRow *rows=qp_view(ref,&length);
        for (unsigned i=0; i<length; i++) CHECK(qp_tuples(reader,rows[i].lane)==rows[i].tuples);
    }
    CHECK(maximum==n);
    qp_release(reader);
    qp_close(ref);
    qp_close(m);
}

void test_worker_retry(void)
{
    QIr *ir=t_fixture("tests/data/observe/parallel.quad");
    if (!ir) return;
    CHECK(!qp_serial_reason(ir));
    for (unsigned n=1; n<=4; n++)
        for (unsigned p=QP_CONTINUOUS; p<=QP_COMPOSED; p++) check_retry(ir,n,p);
    QpMonitor *m=NULL;
    CHECK(qp_open_with(ir,1,&(QpOptions){.workers=QP_WORKERS+1},&m)==QW_ETYPE && !m);
    ir->relation->independent_lanes=false;
    CHECK(qp_serial_reason(ir) && !qp_open_with(ir,1,&(QpOptions){.workers=4},&m) && qp_workers(m)==1);
    qp_close(m);
    qi_free(ir);
}

/* The same range scheduler can complete from the highest rank down
 * or from the lowest up. A barrier, not a sleep, controls the order. */
typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t turn;
    bool reverse;
    unsigned n, finished, order[4], count;
    QpRow *rows;
} Gate;

static QwStatus finish(void *arg, unsigned rank, unsigned begin, unsigned end, QpFrame *cost)
{
    Gate *g=arg;
    pthread_mutex_lock(&g->lock);
    while (g->finished!=(g->reverse ? g->n-1-rank : rank))
        pthread_cond_wait(&g->turn,&g->lock);
    for (unsigned i=begin; i<end; i++) g->rows[i]=(QpRow){i,1u<<((i+g->count)%2)};
    g->order[g->finished++]=rank;
    pthread_cond_broadcast(&g->turn);
    pthread_mutex_unlock(&g->lock);
    cost->work+=end-begin;
    return QW_OK;
}

void test_worker_order(void)
{
    QIr *ir=t_fixture("tests/data/observe/parallel.quad");
    if (!ir) return;
    Gate gate={.lock=PTHREAD_MUTEX_INITIALIZER,.turn=PTHREAD_COND_INITIALIZER,.n=4};
    QpMonitor *m=NULL;
    CHECK(!qp_open_with(ir,1,&(QpOptions){.workers=4},&m));
    if (m && qp_workers(m)==4) for (unsigned t=0; t<48; t++) {
        gate.finished=0;
        gate.count=t;
        gate.reverse=t%2;
        gate.rows=calloc(131,sizeof *gate.rows);
        QpFrame f={.revision=t+1,.fields=1,.old_fields=1};
        CHECK(!qp_parallel(m,131,1,finish,&gate,&f));
        CHECK(f.work==131 && f.partitions==4 && gate.finished==4);
        for (unsigned j=0; j<4; j++) CHECK(gate.order[j]==(t%2 ? 3-j : j));
        const QpFrame *out=NULL;
        CHECK(!qp_publish(m,f,gate.rows,131,&out));
        CHECK(out->count==131);
        for (unsigned i=0; i<131; i++)
            CHECK(out->changes[i].lane==i && out->changes[i].add==(1u<<((i+t)%2)));
    }
    pthread_cond_destroy(&gate.turn);
    pthread_mutex_destroy(&gate.lock);
    qp_close(m);
    qi_free(ir);
}

void test_worker_serial(void)
{
    QIr *ir=t_fixture("tests/data/observe/models.quad");
    if (!ir) return;
    CHECK(qp_serial_reason(ir)!=NULL);
    QpMonitor *m[2]={0};
    for (unsigned i=0; i<2; i++) {
        CHECK(!qp_open_with(ir,1,&(QpOptions){.policy=QP_AUTO,.workers=i ? 4:1},m+i));
        CHECK(qp_workers(m[i])==1);
    }
    for (unsigned t=1; t<=32; t++) {
        const QpFrame *a[2]={0};
        for (unsigned i=0; i<2; i++) {
            CHECK(!qp_select(m[i],&(QpSelection){.all=true,.fields=t%2 ? 1:3},a+i));
            CHECK(!qp_advance(m[i],&(QpInput){.time=t,.base.command={t%2,1}},a+i));
        }
        compare(a[0],a[1]);
        CHECK(qw_hash(qp_world(m[0]))==qw_hash(qp_world(m[1])));
    }
    qp_close(m[0]);
    qp_close(m[1]);
    qi_free(ir);
}
