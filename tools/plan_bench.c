#include "plan_bench.h"
#include "bench_meter.h"

typedef struct {
    uint64_t hash;
    size_t retained, transient, peak, stacks;
    unsigned over;
} Usage;

typedef struct {
    QpOptions opt;
    QpMonitor *monitor;
    Usage usage;
    uint64_t setup[ROUNDS], elapsed[ROUNDS], latency[ROUNDS*(4*STEPS+4)];
    uint64_t changes, rules, visits, probes, validations, promoted, burst, worst, wait, merge, delivery;
    unsigned live, skipped, cold, groups, packed, late;
} Method;

static unsigned methods(const QIr *ir, Method *m)
{
    const QiRelation *r=ir->relation;
    unsigned n=0;
    const QpPolicy modes[]={QP_CONTINUOUS,QP_INCREMENTAL,QP_DEFERRED,QP_COMPOSED,QP_FIDELITY,QP_AUTO};
    for (unsigned workers=1; workers<=4; workers+=3) {
        for (unsigned j=0; j<sizeof modes/sizeof modes[0]; j++) {
            QpPolicy mode=modes[j];
            if (mode==QP_DEFERRED && (!r->recovery.observer || r->recovery.predictive>r->history)) continue;
            if (mode==QP_COMPOSED && (!r->composition || r->composition->joint_reason)) continue;
            if (mode==QP_FIDELITY && !r->fidelity) continue;
            m[n++].opt=(QpOptions){.policy=mode,.workers=workers};
        }
    }
    return n;
}

static void start(const Workload *w, Method *m, bool measure)
{
    m->opt.measure=measure;
    REQUIRE(!qp_open_with(w->ir,1,&m->opt,&m->monitor));
    REQUIRE(qp_workers(m->monitor)==m->opt.workers);
}

static const QpFrame *run(Method *m, const Action *a)
{
    const QpFrame *f=NULL;
    QwStatus st=a->in.time ? qp_advance(m->monitor,&a->in,&f) : qp_select(m->monitor,&a->select,&f);
    REQUIRE(!st && f);
    return f;
}

/* Timed delivery reads every signed row in order. The digest detects
 * changes between verified execution, accounting and timing. */
static uint64_t deliver(uint64_t hash, const QpFrame *f)
{
    hash=31*hash+f->revision;
    hash=31*hash+f->time;
    hash=31*hash+f->fields;
    hash=31*hash+f->count;
    for (unsigned j=0; j<f->count; j++) {
        QpDelta d=f->changes[j];
        hash=31*hash+d.lane;
        hash=31*hash+d.remove;
        hash=31*hash+d.add;
    }
    hash=31*hash+f->relations.count;
    hash=31*hash+f->relations.step;
    for (unsigned j=0; j<f->relations.count; j++) {
        QrelChange d=f->relations.changes[j];
        hash=31*hash+d.table;
        hash=31*hash+d.key;
        hash=31*hash+d.delta;
    }
    return hash;
}

#ifdef QUAD_BENCH_MEMORY
static void account(const Workload *w, Method *m)
{
    Usage u={0};
    REQUIRE(!meter_live());
    meter_reset();
    start(w,m,false);
    u.stacks=qp_storage(m->monitor).thread_stacks;
    u.retained=meter_live();
    u.peak=meter_peak();
    REQUIRE(meter_live()==qp_memory(m->monitor));
    for (unsigned i=0; i<w->requests; i++) {
        meter_reset();
        u.hash=deliver(u.hash,run(m,w->actions+i));
        size_t kept=meter_live(), peak=meter_peak();
        REQUIRE(kept==qp_memory(m->monitor) && peak>=kept);
        if (kept>u.retained) u.retained=kept;
        if (peak>u.peak) u.peak=peak;
        if (peak-kept>u.transient) u.transient=peak-kept;
        u.over+=peak>BUDGET_B;
    }
    qp_close(m->monitor);
    REQUIRE(!meter_live());
    printf("%s %s %u %" PRIu64 " %zu %zu %zu %zu %u\n",w->name,qp_policy_name(m->opt.policy),
           m->opt.workers,u.hash,u.retained,u.transient,u.peak,u.stacks,u.over);
}
#else
static void compare(const QpFrame *a, const QpFrame *b)
{
    REQUIRE(a->step==b->step && a->time==b->time && a->revision==b->revision &&
            a->previous==b->previous && a->lineage==b->lineage);
    REQUIRE(a->fields==b->fields && a->old_fields==b->old_fields && a->count==b->count);
    for (unsigned j=0; j<a->count; j++) {
        QpDelta x=a->changes[j],y=b->changes[j];
        REQUIRE(x.lane==y.lane && x.remove==y.remove && x.add==y.add);
    }
    REQUIRE(a->relations.step==b->relations.step && a->relations.count==b->relations.count);
    for (unsigned j=0; j<a->relations.count; j++) {
        QrelChange x=a->relations.changes[j],y=b->relations.changes[j];
        REQUIRE(x.table==y.table && x.key==y.key && x.delta==y.delta);
    }
}

static void load_usage(Workload *w, Method *m)
{
    char name[64],policy[32];
    unsigned workers;
    Usage *u=&m->usage;
    REQUIRE(scanf("%63s %31s %u %" SCNu64 " %zu %zu %zu %zu %u",name,policy,&workers,
                  &u->hash,&u->retained,&u->transient,&u->peak,&u->stacks,&u->over)==9);
    REQUIRE(!strcmp(name,w->name) && !strcmp(policy,qp_policy_name(m->opt.policy)) &&
            workers==m->opt.workers && u->peak>=u->retained);
}

static uint64_t preflight(Workload *w, Method *m, unsigned n, bool damage)
{
    uint64_t hash=0;
    Oracle *o=ground(w->ir);
    for (unsigned i=0; i<n; i++) {
        load_usage(w,m+i);
        start(w,m+i,true);
    }
    for (unsigned j=0; j<w->requests; j++) {
        ground_step(o,w->ir->relation,w->actions+j);
        const QpFrame *control=NULL;
        for (unsigned i=0; i<n; i++) {
            Method *v=m+i;
            const QpFrame *f=run(v,w->actions+j);
            ground_check(o,w->ir->relation,v->monitor,!i,damage && i==1 && j==3);
            if (i) compare(control,f);
            else { control=f; hash=deliver(hash,f); }
            v->visits+=f->work;
            v->probes+=f->relations.probes;
            v->validations+=f->validations;
            v->changes+=f->count;
            v->rules+=f->relations.count;
            v->wait+=f->wait_ns;
            v->delivery+=f->delivery_ns;
            v->merge+=f->rules_ns;
            if (f->policy==QP_CONTINUOUS) v->live++;
            if (f->policy==QP_INCREMENTAL) v->skipped++;
            if (f->policy==QP_DEFERRED) v->cold++;
            if (f->policy==QP_COMPOSED) v->groups++;
            if (f->policy==QP_FIDELITY) v->packed++;
            if (f->promoted) {
                v->promoted++;
                if (v->burst<f->work) v->burst=f->work;
            }
        }
    }
    for (unsigned i=0; i<n; i++) {
        REQUIRE(m[i].usage.hash==hash);
        qp_close(m[i].monitor);
    }
    ground_free(o);
    return hash;
}

static void trial(const Workload *w, Method *m, unsigned round, uint64_t expected)
{
    uint64_t start_ns=bench_ns(), hash=0;
    start(w,m,false);
    uint64_t begin=bench_ns();
    m->setup[round]=begin-start_ns;
    for (unsigned j=0; j<w->requests; j++) {
        uint64_t now=bench_ns();
        const QpFrame *f=run(m,w->actions+j);
        hash=deliver(hash,f);
        uint64_t elapsed=bench_ns()-now;
        m->latency[round*w->requests+j]=elapsed;
        if (f->promoted && m->worst<elapsed) m->worst=elapsed;
        m->late+=elapsed>BUDGET_US*1000;
    }
    m->elapsed[round]=bench_ns()-begin;
    REQUIRE(hash==expected);
    qp_close(m->monitor);
}

static int ascending(const void *a, const void *b)
{
    uint64_t x=*(const uint64_t *)a, y=*(const uint64_t *)b;
    return (x>y)-(x<y);
}

static void report(Workload *w, Method *m, uint64_t check)
{
    Usage u=m->usage;
    size_t count=w->requests*ROUNDS;
    qsort(m->setup,ROUNDS,sizeof(uint64_t),ascending);
    qsort(m->elapsed,ROUNDS,sizeof(uint64_t),ascending);
    qsort(m->latency,count,sizeof(uint64_t),ascending);
    double elapsed=m->elapsed[ROUNDS/2]/1000.;
    printf("%s,%u,%u,%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%s,%u,%u,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f",
           w->name,w->ir->relation->lanes,w->steps,w->requests,w->patches,w->blocks,w->differences,
           qp_policy_name(m->opt.policy),m->opt.workers,ROUNDS,w->compile/1000.,w->generate/1000.,check/1e6,
           m->setup[ROUNDS/2]/1000.,elapsed/1000.,elapsed/w->requests);
    unsigned ranks[]={50,95,99,100};
    for (unsigned j=0; j<4; j++) printf(",%.3f",m->latency[(count*ranks[j]+99)/100-1]/1000.);
    printf(",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%.3f,%zu,%zu,%zu,%zu,%zu,%u,%u,"
           "%" PRIu64 ",%" PRIu64 ",%.3f,%.3f,%.3f,%u,%u,%u,%u,%u,%" PRIx64 ",yes\n",
           m->visits,m->validations,m->probes,m->promoted,m->burst,m->worst/1000.,
           u.retained,u.transient,u.peak,u.stacks,qrel_index_bytes(w->ir->relations),m->late,u.over,
           m->changes,m->rules,m->wait/(1000.*w->requests),m->merge/(1000.*w->requests),m->delivery/(1000.*w->requests),
           m->live,m->skipped,m->cold,m->groups,m->packed,u.hash);
}
#endif

int main(int argc, char **argv)
{
    bool quick=argc>1 && !strcmp(argv[1],"--quick");
    if (argc>3 || (argc>1 && !quick)) return 2;
#ifndef QUAD_BENCH_MEMORY
    bool damage=argc==3 && !strcmp(argv[2],"--damage");
    if (argc==3 && !damage) return 2;
    puts("case,lanes,steps,revisions,patches,blocks,changed_inputs,method,workers,rounds,"
         "compile_us,generate_us,preflight_ms,setup_us,elapsed_ms,mean_us,p50_us,p95_us,p99_us,max_us,"
         "work,validations,probes,promotions,burst,promotion_us,retained_B,transient_B,peak_B,stack_B,index_B,"
         "late_1ms,over_1MiB,changes,rule_changes,wait_us,rules_us,delta_us,live,incremental,deferred,composed,packed,digest,verified");
#endif
    for (unsigned k=0; k<18; k++) {
        Workload w;
        prepare(&w,cases[k],quick);
        Method m[METHOD_COUNT]={0};
        unsigned n=methods(w.ir,m);
#ifdef QUAD_BENCH_MEMORY
        for (unsigned i=0; i<n; i++) account(&w,m+i);
#else
        uint64_t begin=bench_ns();
        uint64_t hash=preflight(&w,m,n,damage);
        uint64_t check=bench_ns()-begin;
        for (unsigned round=0; round<ROUNDS; round++)
            for (unsigned i=0; i<n; i++) trial(&w,m+(i+3*round)%n,round,hash);
        for (unsigned i=0; i<n; i++) report(&w,m+i,check);
#endif
        finish(&w);
        fflush(stdout);
    }
#ifndef QUAD_BENCH_MEMORY
    char extra;
    REQUIRE(scanf(" %c",&extra)==EOF);
#endif
    return ferror(stdout) ? 1 : 0;
}
