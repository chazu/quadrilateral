#include "observe/monitor.h"
#include "quad/fidelity.h"
#include <pthread.h>
#include <stdlib.h>
#include <time.h>

uint64_t qp_now_ns(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC,&t)) return 0;
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}

typedef struct {
    QpTeam *team;
    pthread_t thread;
    unsigned rank, first, end;
    QwStatus status;
    QpFrame cost;
} Worker;

struct QpTeam {
    pthread_mutex_t lock;
    pthread_cond_t start, done;
    uint64_t generation;
    bool stop;
    size_t stacks;
    unsigned count, pending;
    QpRange run;
    void *ctx;
    Worker task[];
};

const char *qp_serial_reason(const QIr *ir)
{
    const QiRelation *r=ir ? ir->relation : NULL;
    if (ir && ir->bridge) return "one mixed boundary and its physical inputs";
    if (!r && ir && ir->word) return "periodic taps read shared sites";
    if (!r && ir && ir->affine) return "correlated choices in one affine relation";
    if (!r && ir && ir->ntimelines) return "one calendar and world clock";
    if (!r || !r->independent_lanes) return "no proof of disjoint replicas";
    if (r->authority) return "one authoritative journal and mutable world";
    if (r->fidelity && r->fidelity->owner!=QI_NONE) return "one model owner, clock and stock transfer";
    if (ir->relations && ir->relations->entails) return "shared feedback into the world";
    if (r->lanes<2) return "one lane keeps shared witnesses and feedback together";
    return NULL;
}

unsigned qp_workers(const QpMonitor *m) { return !m ? 0 : m->team ? m->team->count : 1; }
size_t qp_team_bytes(const QpTeam *t) { return t ? sizeof *t+t->count*sizeof(Worker) : 0; }
size_t qp_team_stacks(const QpTeam *t) { return t ? t->stacks : 0; }

static void execute(Worker *w)
{
    QpTeam *t=w->team;
    w->cost=(QpFrame){0};
    w->status=t->run(t->ctx,w->rank,w->first,w->end,&w->cost);
}

static void *worker(void *arg)
{
    Worker *w=arg;
    QpTeam *t=w->team;
    uint64_t seen=0;
    pthread_mutex_lock(&t->lock);
    for (;;) {
        while (!t->stop && t->generation==seen) pthread_cond_wait(&t->start,&t->lock);
        if (t->stop) break;
        seen=t->generation;
        if (w->first==w->end) continue;
        pthread_mutex_unlock(&t->lock);
        execute(w);
        pthread_mutex_lock(&t->lock);
        if (!--t->pending) pthread_cond_signal(&t->done);
    }
    pthread_mutex_unlock(&t->lock);
    return NULL;
}

void qp_team_free(QpTeam *t)
{
    if (!t) return;
    pthread_mutex_lock(&t->lock);
    t->stop=true;
    pthread_cond_broadcast(&t->start);
    pthread_mutex_unlock(&t->lock);
    for (unsigned i=1; i<t->count; i++) pthread_join(t->task[i].thread,NULL);
    pthread_cond_destroy(&t->start);
    pthread_cond_destroy(&t->done);
    pthread_mutex_destroy(&t->lock);
    free(t);
}

QpTeam *qp_team_new(unsigned count)
{
    if (count<2 || count>QP_WORKERS) return NULL;
    QpTeam *t=calloc(1,sizeof *t+count*sizeof(Worker));
    if (!t) return NULL;
    if (pthread_mutex_init(&t->lock,NULL)) { free(t); return NULL; }
    if (pthread_cond_init(&t->start,NULL)) { pthread_mutex_destroy(&t->lock); free(t); return NULL; }
    if (pthread_cond_init(&t->done,NULL)) {
        pthread_mutex_destroy(&t->lock);
        pthread_cond_destroy(&t->start);
        free(t);
        return NULL;
    }
    pthread_attr_t attr;
    if (!pthread_attr_init(&attr)) {
        size_t size;
        if (!pthread_attr_getstacksize(&attr,&size)) t->stacks=size*(count-1);
        pthread_attr_destroy(&attr);
    }
    for (unsigned i=0; i<count; i++) {
        Worker *w=t->task+i;
        w->team=t;
        w->rank=i;
        if (i && pthread_create(&w->thread,NULL,worker,w)) { qp_team_free(t); return NULL; }
        t->count++;
    }
    return t;
}

/* One caller submits a generation and handles range zero. The next
 * generation cannot start until all active tasks have returned. No
 * task writes the published state, the log or the delivery order. */
QwStatus qp_parallel(const QpMonitor *m, uint32_t count, unsigned grain, QpRange run, void *ctx, QpFrame *f)
{
    if (!count) return QW_OK;
    if (!grain) return QW_ETYPE;
    QpTeam *t=m->team;
    unsigned blocks=(count-1)/grain+1;
    if (!t || blocks==1) return run(ctx,0,0,count,f);
    unsigned n=blocks<t->count ? blocks : t->count;
    pthread_mutex_lock(&t->lock);
    t->run=run;
    t->ctx=ctx;
    t->pending=n-1;
    for (unsigned i=0; i<t->count; i++) {
        Worker *w=t->task+i;
        w->first=i<n ? grain*((uint64_t)i*blocks/n) : count;
        w->end=i+1<n ? grain*((uint64_t)(i+1)*blocks/n) : count;
    }
    t->generation++;
    pthread_cond_broadcast(&t->start);
    pthread_mutex_unlock(&t->lock);
    execute(t->task);
    uint64_t start=m->opt.measure ? qp_now_ns() : 0;
    pthread_mutex_lock(&t->lock);
    while (t->pending) pthread_cond_wait(&t->done,&t->lock);
    pthread_mutex_unlock(&t->lock);
    if (start) f->wait_ns+=qp_now_ns()-start;
    if (n>f->partitions) f->partitions=n;
    for (unsigned i=0; i<n; i++) {
        const Worker *w=t->task+i;
        if (w->status) return w->status;
        f->work+=w->cost.work;
        f->restored+=w->cost.restored;
        f->validations+=w->cost.validations;
        f->map_work+=w->cost.map_work;
        f->contributions+=w->cost.contributions;
    }
    return QW_OK;
}
