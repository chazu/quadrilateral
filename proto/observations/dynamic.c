#include "check.h"
#include "focus.h"
#include <time.h>

/* An affine family over Z/(2^32). The command (a,b) acts on lane i by
 * x[i] <- a*x[i] + (i+1)*b. The sum evolves without consulting any lane.
 * The checkpoint may be arbitrary. Only the test driver knows the oracle. */
typedef struct { uint32_t a,b; } Command;
typedef enum { ALWAYS, REPLAY, COMPOSE, PROJECT } Policy;
enum { CAP=64 };
typedef struct {
    Policy policy;
    unsigned n;
    uint32_t *x, sum, weight, probe;
    Command *history;
    unsigned pending;
    bool fine;
} State;

typedef struct {
    const Fixture *fixture;
    State state;
    QWorld *world;
    QwPhen source;
    Stream stream;
    View replica;
    unsigned raises, lowers, passes, changes;
    int count;
} Run;

static uint64_t bit(unsigned i) { return UINT64_C(1)<<i; }

static void transform(uint32_t *x, unsigned n, Command c)
{
    for (unsigned i=0; i<n; i++) x[i]=c.a*x[i]+(i+1)*c.b;
}

static void advance(Run *r, Command c)
{
    State *s=&r->state;
    s->sum=c.a*s->sum+s->weight*c.b;
    if (s->policy==PROJECT) {
        s->probe=c.a*s->probe+(s->n/2+1)*c.b;
    } else if (s->fine) {
        transform(s->x,s->n,c);
        r->passes++;
    } else if (s->policy==COMPOSE) {
        Command h=s->history[0];
        s->history[0]=(Command){c.a*h.a,c.a*h.b+c.b};
        s->pending=1;
    } else if (s->pending<CAP) {
        s->history[s->pending++]=c;
    } else {
        s->pending=CAP+1; /* expired. Continue to answer coarse requests. */
    }
}

static unsigned slots(Policy p) { return p==REPLAY ? CAP : p==COMPOSE ? 1 : 0; }

static State initial(Policy p, unsigned n, const uint32_t *x)
{
    State s={.policy=p,.n=n,.fine=true};
    for (unsigned i=0; i<n; i++) {
        s.sum+=x[i];
        s.weight+=i+1;
    }
    if (p==PROJECT) s.probe=x[n/2];
    else {
        s.x=malloc(n*sizeof *x);
        CHECK(s.x);
        memcpy(s.x,x,n*sizeof *x);
    }
    if (slots(p)) {
        s.history=calloc(slots(p),sizeof(Command));
        CHECK(s.history);
    }
    return s;
}

static void start(Run *r, const Fixture *f, Policy p, unsigned n, const uint32_t *x)
{
    *r=(Run){.fixture=f,.state=initial(p,n,x)};
    WORLD(qi_instantiate(f->plan.ir,1,&f->opts,&r->world,NULL));
    WORLD(qw_run(r->world,0));
    WORLD(qw_find_phenomenon(r->world,"source",&r->source));
    CHECK(subscribe(&r->stream,&f->plan,r->world));
    r->replica=r->stream.last;
}

static void finish(Run *r)
{
    qw_free(r->world);
    free(r->state.x);
    free(r->state.history);
}

static uint64_t truth_mask(uint32_t v) { return 1u+(v>>31); }

/* Demand applies at this boundary, before taking the next command.
 * A refusal consumes neither the command nor a subscription revision.
 * The caller publishes once after all writes and any model change settle. */
static bool publish(Run *r, uint64_t demand, const Command *c, bool restore, Frame *d)
{
    State *s=&r->state;
    const Fixture *f=r->fixture;
    if (demand>=bit(f->plan.count)) return false;
    bool detail=(demand & bit(f->detail))!=0;
    bool audit=(demand & bit(f->audit))!=0;
    if (audit && s->policy==PROJECT) return false;
    bool fine=(demand & f->fine_keys) || s->policy==ALWAYS || s->policy==PROJECT;
    if (fine!=s->fine) {
        if (fine) {
            if (s->pending>CAP) return false;
            /* Fold the triggering command into a composable backlog.
             * We only publish the settled endpoint of this transaction. */
            if (s->policy==COMPOSE && c) {
                advance(r,*c);
                c=NULL;
            }
            for (unsigned j=0; j<s->pending; j++) transform(s->x,s->n,s->history[j]);
            r->passes+=s->pending;
            r->raises++;
        } else {
            s->history[0]=(Command){1,0};
            r->lowers++;
        }
        s->pending=0;
        WORLD(qw_switch_to(r->world,r->source,fine ? "fine" : "coarse"));
        s->fine=fine;
    }
    if (c) advance(r,*c);
    WORLD(qw_input_set(r->world,fine ? "source.fine.bit" : "source.coarse.bit",truth_mask(s->sum)));
    if (detail) {
        uint32_t value=s->policy==PROJECT ? s->probe : s->x[s->n/2];
        WORLD(qw_input_set(r->world,"probe.bit",truth_mask(value)));
    }
    if (audit) {
        uint32_t parity=0;
        for (unsigned i=0; i<s->n; i++) parity^=s->x[i];
        WORLD(qw_input_set(r->world,"parity.bit",truth_mask(parity)));
    }
    *d=sample_selected(&r->stream,demand,restore);
    r->changes+=d->count;
    /* Private world with a single subscriber. Release only consumed entries. */
    qw_changes_discard(r->world,UINT64_MAX);
    return true;
}

static bool same(const char *a, const char *b)
{
    return a && b ? !strcmp(a,b) : a==b;
}

/* Independent, always materialized vector. Recompute the actual sum and
 * compare the entire signed difference, including absent keys. Metadata
 * describes the chosen representation, never the oracle's own binding. */
static void verify(Run *r, uint32_t *x, uint64_t demand, const Command *c, bool restore)
{
    const Fixture *f=r->fixture;
    State *s=&r->state;
    Frame d;
    CHECK(publish(r,demand,c,restore,&d));
    uint32_t sum=0, high=0;
    for (unsigned i=0; i<s->n; i++) {
        if (c) x[i]=(uint32_t)((uint64_t)c->a*x[i]+(uint64_t)c->b*(1+i));
        sum+=x[i];
        high+=x[i]>=0x80000000u;
    }
    bool fine=s->policy==PROJECT || s->policy==ALWAYS || (demand & (bit(f->detail)|bit(f->audit)));
    CHECK(s->fine==fine && sum==s->sum);
    if (s->policy==PROJECT) CHECK(s->probe==x[s->n/2]);
    else if (fine) CHECK(!memcmp(x,s->x,s->n*sizeof *x));
    CHECK(d.time==qw_now(r->world));
    verify_delta(f,&d,&r->replica,&r->count,fine,demand,sum>=0x80000000u,
                 x[s->n/2]>=0x80000000u,high&1);
}

void verify_delta(const Fixture *f, Frame *frame, View *replica, int *count,
                  bool fine, uint64_t demand, bool total, bool detail, bool audit)
{
    Frame d=*frame;
    const char *expected[MAX_WATCH]={0};
    expected[f->audit]=audit ? "true" : "false";
    expected[f->total]=total ? "true" : "false";
    expected[f->detail]=detail ? "true" : "false";
    expected[f->binding]=fine ? "source.fine.signal" : "source.coarse.signal";
    expected[f->model]=fine ? "fine" : "coarse";
    unsigned j=0;
    CHECK(d.enabled==demand);
    for (unsigned i=0; i<f->plan.count; i++) {
        if (!(demand & bit(i))) expected[i]=NULL;
        if (same(expected[i],replica->values[i].symbol)) continue;
        CHECK(j<d.count && d.pair[j].key==i);
        CHECK(same(d.pair[j].remove.symbol,replica->values[i].symbol) && same(d.pair[j].add.symbol,expected[i]));
        j++;
    }
    CHECK(j==d.count);
    /* A downstream count consumes only signed changes, even on drops. */
    int target=0;
    for (unsigned i=0; i<f->plan.count; i++) {
        target+=same(expected[i],"true");
    }
    for (unsigned i=0; i<d.count; i++)
        *count+=same(d.pair[i].add.symbol,"true")-same(d.pair[i].remove.symbol,"true");
    CHECK(*count==target);
    Frame bad=d;
    bad.enabled^=bit(f->detail);
    CHECK(!apply_frame(replica,&bad));
    CHECK(apply_frame(replica,&d) && !apply_frame(replica,&d));
    for (unsigned i=0; i<f->plan.count; i++) CHECK(same(replica->values[i].symbol,expected[i]));
}

static uint32_t random_word(uint32_t *seed)
{
    return *seed=*seed*1664525u+1013904223u;
}

static Command draw(uint32_t *seed)
{
    uint32_t a=random_word(seed)|1;
    return (Command){a,random_word(seed)};
}

/* Equal modular total and equal midpoint, opposite parity. The two-scalar
 * projection cannot produce an exact answer even with unlimited CPU. */
static void collision(const Fixture *f)
{
    uint32_t x[2][8]={{0},{0x80000000u,0x40000000u,0x40000000u}};
    uint64_t small=bit(f->total)|bit(f->detail);
    for (Policy p=ALWAYS; p<=PROJECT; p++) {
        for (int j=0; j<2; j++) {
            Run r;
            start(&r,f,p,8,x[j]);
            verify(&r,x[j],small,NULL,false);
            CHECK(!r.state.sum && !x[j][4]);
            verify(&r,x[j],bit(f->total),NULL,false);
            if (p==PROJECT) {
                Frame d;
                Command c={2,1};
                CHECK(!publish(&r,31,&c,false,&d));
                CHECK(r.stream.last.revision==2 && !r.state.sum && !r.state.probe);
                verify(&r,x[j],small,NULL,false);
            } else {
                verify(&r,x[j],31,NULL,false);
                CHECK(same(r.replica.values[f->audit].symbol,j ? "true" : "false"));
            }
            finish(&r);
        }
    }
    printf("Audit: same sum and midpoint, opposite parity. Projection refused both widenings.\n");
}

static void matrix(const Fixture *f)
{
    unsigned changes=0, revisions=0, switches=0, pairs=0;
    for (Policy p=ALWAYS; p<=PROJECT; p++) {
        uint32_t x[17], seed=42;
        for (unsigned i=0; i<17; i++) x[i]=random_word(&seed);
        Run r;
        start(&r,f,p,17,x);
        for (unsigned a=0; a<32; a++) for (unsigned b=0; b<32; b++) {
            if (p==PROJECT && ((a|b)&bit(f->audit))) continue;
            pairs++;
            Command c=draw(&seed);
            verify(&r,x,a,&c,false);
            verify(&r,x,b,NULL,false);
            verify(&r,x,a,&c,false);
        }
        revisions+=r.replica.revision;
        changes+=r.changes;
        switches+=r.raises+r.lowers;
        finish(&r);
    }
    printf("Dynamic: %u supported policy/demand pairs, %u revisions, %u changed keys, %u switches\n",
           pairs,revisions,changes,switches);
}

/* Snapshot the host checkpoint and recovery evidence together with the
 * world. The stream and replica stay live across restore. */
static void lifecycle(const Fixture *f)
{
    enum { N=12 };
    uint32_t x[N]={0}, seed=207;
    uint64_t coarse=31^(bit(f->detail)|bit(f->audit));
    for (Policy p=REPLAY; p<=COMPOSE; p++) {
        Run r;
        start(&r,f,p,N,x);
        verify(&r,x,31,NULL,false);
        for (unsigned i=0; i<7; i++) {
            Command c=draw(&seed);
            verify(&r,x,coarse,&c,false);
        }
        void *snapshot;
        size_t len;
        WORLD(qw_snapshot(r.world,&snapshot,&len));
        State saved=r.state;
        uint32_t before[N], anchor[N];
        Command history[CAP];
        memcpy(before,x,sizeof x);
        memcpy(anchor,r.state.x,sizeof anchor);
        memcpy(history,r.state.history,slots(p)*sizeof(Command));

        WORLD(qw_run(r.world,2));
        for (unsigned i=7; i<CAP; i++) {
            Command c=draw(&seed);
            verify(&r,x,coarse,&c,false);
        }
        verify(&r,x,31,NULL,false); /* inclusive capacity */
        for (unsigned i=0; i<CAP+1; i++) {
            Command c=draw(&seed);
            verify(&r,x,coarse,&c,false);
        }
        if (p==REPLAY) {
            uint64_t hash=qw_hash(r.world);
            Run old=r;
            Command c=draw(&seed);
            Frame rejected;
            CHECK(!publish(&r,31,&c,false,&rejected));
            CHECK(qw_hash(r.world)==hash && r.stream.last.revision==old.stream.last.revision);
            CHECK(!r.state.fine && r.state.sum==old.state.sum && r.state.pending==CAP+1);
            verify(&r,x,coarse,&c,false);
        } else verify(&r,x,31,NULL,false);

        WORLD(qw_restore(r.world,snapshot,len));
        free(snapshot);
        r.state=saved;
        memcpy(x,before,sizeof x);
        memcpy(r.state.x,anchor,sizeof anchor);
        memcpy(r.state.history,history,slots(p)*sizeof(Command));
        CHECK(qw_now(r.world)==0 && r.replica.time==2);
        verify(&r,x,31,NULL,true); /* widen on the rewind itself */
        CHECK(r.replica.time==0);

        View slow=r.replica;
        verify(&r,x,0,NULL,false); /* delivery to slow was lost */
        Frame next;
        CHECK(publish(&r,coarse,NULL,false,&next));
        CHECK(!apply_frame(&slow,&next) && apply_frame(&r.replica,&next));
        slow=r.stream.last; /* replace desynchronized consumer from snapshot */
        Frame resumed;
        CHECK(publish(&r,31,NULL,false,&resumed));
        CHECK(apply_frame(&slow,&resumed) && apply_frame(&r.replica,&resumed));
        for (unsigned i=0; i<f->plan.count; i++) CHECK(same(slow.values[i].symbol,r.replica.values[i].symbol));
        r.count=0;
        for (unsigned i=0; i<f->plan.count; i++) r.count+=same(slow.values[i].symbol,"true");
        verify(&r,x,31,NULL,false);
        finish(&r);
    }
    printf("Recovery: log accepted 64, refused 65 atomically, composition recovered both, restore and gap checks passed\n");
}

enum { STEPS=4160, REPEATS=5 };

static double cpu_us(void)
{
    struct timespec ts;
    CHECK(clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&ts)==0);
    return 1000000.0*ts.tv_sec+ts.tv_nsec/1000.0;
}

static int by_time(const void *a, const void *b)
{
    double x=*(const double *)a,y=*(const double *)b;
    return (x>y)-(x<y);
}

static uint64_t request(const Fixture *f, unsigned i, unsigned gap, unsigned burst, bool audit)
{
    return bit(f->total) | (i%(gap+burst)>=gap ? bit(audit ? f->audit : f->detail) : 0);
}

/* The measured loop includes world calls, model switches, recovery,
 * invalidation, publication and application to a separate replica.
 * The detailed comparison and per-switch latency sampling run separately. */
static void cost(const Fixture *f, unsigned n, unsigned gap, unsigned burst, bool audit)
{
    int policies=audit ? 3 : 4;
    uint32_t seed=277;
    uint32_t *x=malloc(n*sizeof *x), *reference=malloc(n*sizeof *reference);
    CHECK(x && reference);
    for (unsigned i=0; i<n; i++) x[i]=random_word(&seed);
    Command commands[STEPS];
    for (unsigned i=0; i<STEPS; i++) commands[i]=draw(&seed);
    unsigned steps=STEPS/(gap+burst)*(gap+burst);
    const char *names[]={"always","replay","compose","project"};
    double times[4][REPEATS];
    unsigned passes[4], switches[4], changes[4];
    for (int p=0; p<policies; p++) {
        Run r;
        start(&r,f,p,n,x);
        memcpy(reference,x,n*sizeof *x);
        for (unsigned i=0; i<steps; i++)
            verify(&r,reference,request(f,i,gap,burst,audit),&commands[i],false);
        passes[p]=r.passes;
        switches[p]=r.raises+r.lowers;
        changes[p]=r.changes;
        CHECK(changes[p]==changes[ALWAYS]);
        finish(&r);
    }
    for (int trial=0; trial<REPEATS; trial++) for (int k=0; k<policies; k++) {
        Policy p=(trial+k)%policies;
        Run r;
        start(&r,f,p,n,x);
        Frame frame;
        double begin=cpu_us();
        for (unsigned i=0; i<steps; i++) {
            CHECK(publish(&r,request(f,i,gap,burst,audit),&commands[i],false,&frame));
            CHECK(apply_frame(&r.replica,&frame));
        }
        times[p][trial]=(cpu_us()-begin)/steps;
        CHECK(r.changes==changes[p] && r.replica.revision==steps);
        if (p!=PROJECT) CHECK(!memcmp(reference,r.state.x,n*sizeof *x));
        finish(&r);
    }
    for (int p=0; p<policies; p++) {
        qsort(times[p],REPEATS,sizeof(double),by_time);
        size_t bytes=sizeof(State)+(p==PROJECT ? 0 : n*sizeof *x)+slots(p)*sizeof(Command);
        printf("n=%u gap=%u burst=%u need=%s policy=%s steps=%u switches=%u passes=%u changes=%u bytes=%zu us=%.3f min=%.3f max=%.3f\n",
               n,gap,burst,audit ? "audit" : "detail",names[p],steps,switches[p],passes[p],changes[p],bytes,
               times[p][REPEATS/2],times[p][0],times[p][REPEATS-1]);
    }
    free(reference);
    free(x);
}

/* Equal workload on all four paths. Time just the first detailed
 * boundary after 64 coarse commands, including the triggering command. */
static void latency(const Fixture *f)
{
    enum { N=16384, SAMPLES=101 };
    uint32_t *x=calloc(N,sizeof *x);
    CHECK(x);
    const char *names[]={"always","replay","compose","project"};
    for (Policy p=ALWAYS; p<=PROJECT; p++) {
        Run r;
        start(&r,f,p,N,x);
        uint32_t seed=273;
        double us[SAMPLES];
        for (unsigned j=0; j<SAMPLES; j++) {
            for (unsigned i=0; i<=CAP; i++) {
                Frame frame;
                Command c=draw(&seed);
                double before=i==CAP ? cpu_us() : 0;
                CHECK(publish(&r,request(f,i,CAP,1,false),&c,false,&frame));
                CHECK(apply_frame(&r.replica,&frame));
                if (i==CAP) us[j]=cpu_us()-before;
            }
        }
        qsort(us,SAMPLES,sizeof(double),by_time);
        printf("widen_us policy=%s median=%.3f p95=%.3f\n",names[p],us[50],us[95]);
        finish(&r);
    }
    free(x);
}

static void benchmark(const Fixture *f)
{
    const unsigned sizes[]={16,1024,16384};
    for (unsigned j=0; j<3; j++) {
        cost(f,sizes[j],1,1,false);
        cost(f,sizes[j],64,64,false);
        cost(f,sizes[j],64,1,false);
    }
    cost(f,16384,1,1,true);
    cost(f,16384,64,64,true);
    cost(f,16384,64,1,true);
    latency(f);
}

static QkResult change(QkInstance *i, QkCall *call)
{
    (void)i;
    (void)call;
    return QK_OK; /* the host stages the new representation */
}

void dynamic(bool bench)
{
    static const QkKernel map={
        .abi_version=QK_ABI_VERSION,.size=sizeof map,.qr_version=QR_VERSION,
        .name="focus.change",.flags=QK_MAP|QK_STATELESS,.map=change
    };
    const QkKernel *kernels[]={&map};
    Fixture f={.opts={.kernels=kernels,.nkernels=1}};
    Front *front=load_source("proto/observations/focus.quad",NULL);
    QIr *ir=qf_elaborate(front,&f.opts);
    if (!ir) diagnostics(front);
    CHECK(ir && compile_plan(front,ir,&f.plan) && f.plan.count==5);
    uint32_t fine=type_lookup(front,qf_sym(front,"#FineWatch"));
    CHECK(fine!=QF_BOTTOM);
    for (unsigned i=0; i<f.plan.count; i++) {
        const char *k=f.plan.watch[i].key;
        uint32_t j=qf_instance(front,k);
        CHECK(j!=QF_BOTTOM);
        if (is_subtype(front,front->insts.v[j].node->type,fine)) f.fine_keys|=bit(i);
        if (!strcmp(k,"total")) f.total=i;
        else if (!strcmp(k,"detail")) f.detail=i;
        else if (!strcmp(k,"audit")) f.audit=i;
        else if (!strcmp(k,"binding")) f.binding=i;
        else if (!strcmp(k,"model")) f.model=i;
        else CHECK(false);
    }
    CHECK(f.fine_keys==(bit(f.detail)|bit(f.audit)));
    if (!getenv("QUAD_NONLINEAR_ONLY")) {
        collision(&f);
        matrix(&f);
        lifecycle(&f);
        if (bench) benchmark(&f);
    }
    if (!getenv("QUAD_DYNAMIC_ONLY"))
        nonlinear(&f,getenv("QUAD_NONLINEAR_BENCH")!=NULL);
    qi_free(ir);
    qf_free(front);
}
