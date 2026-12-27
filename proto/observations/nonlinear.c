#include "check.h"
#include "focus.h"
#include "ring.h"
#include <time.h>

/* A synchronous ring over 32-bit words. Flux on edge (i,i+1) is
 * x[i]*x[i+1]. The new lane receives left flux and sends right flux,
 * scales by g, then receives external forcing. The optional square term
 * breaks closure of the total. See NONLINEAR.md for the recovery proof. */
enum { WIDTH=2*H-1 };
typedef enum { EAGER, DEFER, LOCAL, STRIP } Method;
typedef struct {
    unsigned n, g, width;
    uint32_t *x, *scratch;
    uint32_t sum, weight;
    unsigned first, len;
    Input *log;
} Ring;
typedef struct {
    const Fixture *f;
    Method method;
    Ring r;
    QWorld *world;
    QwPhen source;
    Stream stream;
    View replica;
    bool fine;
    uint32_t point, parity;
    int count;
    unsigned switches, changes, passes, flushes, discarded;
    uint64_t cells;
    size_t minbytes, maxbytes;
} Trial;

static uint64_t key(unsigned k) { return UINT64_C(1)<<k; }

static size_t retained(const Trial *t)
{
    const Ring *r=&t->r;
    return sizeof *r+(r->log ? H*sizeof(Input) : 0)+(r->x ? 2*r->width*sizeof(uint32_t) : 0);
}

static void buffers(Ring *r)
{
    r->x=calloc(r->width,sizeof *r->x);
    r->scratch=malloc(r->width*sizeof *r->scratch);
    CHECK(r->x && r->scratch);
}

static void release(Ring *r)
{
    free(r->x);
    free(r->scratch);
    r->x=r->scratch=NULL;
}

static void begin(Trial *t, const Fixture *f, Method m, unsigned n, unsigned g, const uint32_t *x)
{
    CHECK(n>=3 && (g==1 || g==2));
    *t=(Trial){.f=f,.method=m,.r={.n=n,.g=g},.fine=true};
    Ring *r=&t->r;
    CHECK(m!=STRIP || (g==2 && n>=WIDTH));
    r->width=m==STRIP ? WIDTH : n;
    buffers(r);
    if (m==LOCAL || m==DEFER) {
        r->log=malloc(H*sizeof(Input));
        CHECK(r->log);
    }
    memcpy(r->x,m==STRIP ? x+n/2-(H-1) : x,r->width*sizeof *x);
    for (unsigned i=0; i<n; i++) {
        r->sum+=x[i];
        r->weight+=i+1;
    }
    t->maxbytes=t->minbytes=retained(t);
    WORLD(qi_instantiate(f->plan.ir,1,&f->opts,&t->world,NULL));
    WORLD(qw_run(t->world,0));
    WORLD(qw_find_phenomenon(t->world,"source",&t->source));
    CHECK(subscribe(&t->stream,&f->plan,t->world));
    t->replica=t->stream.last;
}

static void end(Trial *t)
{
    qw_free(t->world);
    release(&t->r);
    free(t->r.log);
}

static void step(Trial *t, Input u)
{
    Ring *r=&t->r;
    unsigned n=r->n;
    const uint32_t *restrict x=r->x;
    uint32_t *restrict y=r->scratch;
    y[0]=update(x[n-1],x[0],x[1],r->g,u,0);
    for (unsigned i=1; i+1<n; i++) y[i]=update(x[i-1],x[i],x[i+1],r->g,u,i);
    y[n-1]=update(x[n-2],x[n-1],x[0],r->g,u,n-1);
    r->scratch=r->x;
    r->x=y;
    t->cells+=n;
    t->passes++;
}

static void recover_ring(Trial *t)
{
    Ring *r=&t->r;
    if (!r->x) {
        CHECK(r->g==2 && r->len==H);
        buffers(r); /* after H steps any starting vector suffices */
    }
    for (unsigned i=0; i<r->len; i++) step(t,r->log[(r->first+i)%H]);
    r->first=r->len=0;
}

/* Radius one. At depth h the next row has 2h-1 entries. Replicate
 * wrapped indices when the cone is wider than the ring. */
static uint32_t midpoint(Trial *t)
{
    Ring *r=&t->r;
    CHECK(r->n && r->len<=H);
    if (!r->len) return r->x[r->n/2];
    unsigned start=(r->n/2+r->n-r->len%r->n)%r->n;
    uint32_t row[2*H+1]={0};
    unsigned lane[2*H+1]={0};
    for (unsigned i=0; i<=2*r->len; i++) {
        lane[i]=(start+i)%r->n;
        row[i]=r->x ? r->x[lane[i]] : 0;
    }
    for (unsigned j=0; j<r->len; j++) {
        Input u=r->log[(r->first+j)%H];
        unsigned stop=2*(r->len-j);
        for (unsigned i=1; i<stop; i++)
            row[i-1]=update(row[i-1],row[i],row[i+1],r->g,u,lane[i+j]);
    }
    t->cells+=r->len*r->len;
    return row[0];
}

/* Strong fixed baseline for a single known location. Ghost neighbors
 * affect the center only after H steps, when their influence vanishes. */
static void strip_step(Ring *r, Input u)
{
    const uint32_t *x=r->x;
    uint32_t *y=r->scratch;
    unsigned start=r->n/2-(H-1);
    y[0]=update(0,x[0],x[1],2,u,start);
    for (unsigned i=1; i<WIDTH-1; i++) y[i]=update(x[i-1],x[i],x[i+1],2,u,start+i);
    y[WIDTH-1]=update(x[WIDTH-2],x[WIDTH-1],0,2,u,start+WIDTH-1);
    r->scratch=r->x;
    r->x=y;
}

static void advance(Trial *t, Input u, bool leak, bool full)
{
    Ring *r=&t->r;
    r->sum=r->g*r->sum+u.a*r->weight+u.b*r->n;
    if (t->method==STRIP) {
        strip_step(r,u);
        t->cells+=WIDTH;
        return;
    }
    if (leak || t->method==EAGER) {
        recover_ring(t);
        step(t,u);
        if (leak) {
            /* The previous state is still available in scratch. */
            for (unsigned i=0; i<r->n; i++) {
                uint32_t extra=r->scratch[i]*r->scratch[i];
                r->x[i]+=extra;
                r->sum+=extra;
            }
        }
        return;
    }
    if (r->len==H) {
        if (r->g==1) {
            recover_ring(t); /* never drop unproved history */
            t->flushes++;
        } else {
            r->first=(r->first+1)%H;
            r->len--;
        }
    }
    r->log[(r->first+r->len)%H]=u;
    r->len++;
    if (full) recover_ring(t);
    else if (r->g==2 && r->len==H && r->x) {
        release(r);
        t->discarded++;
    }
}

static bool publish(Trial *t, uint64_t demand, const Input *u, bool leak, Frame *d)
{
    const Fixture *f=t->f;
    Ring *r=&t->r;
    bool audit=demand & key(f->audit);
    if (t->method==STRIP && (audit || leak)) return false;
    bool fine=t->method==EAGER || t->method==STRIP || leak || (demand & f->fine_keys);
    bool full=audit || (t->method==DEFER && fine);
    if (u) advance(t,*u,leak,full);
    else if (full) recover_ring(t);
    if (fine!=t->fine) {
        WORLD(qw_switch_to(t->world,t->source,fine ? "fine" : "coarse"));
        t->fine=fine;
        t->switches++;
    }
    WORLD(qw_input_set(t->world,fine ? "source.fine.bit" : "source.coarse.bit",1+(r->sum>>31)));
    if (demand & key(f->detail)) {
        t->point=t->method==STRIP ? r->x[H-1] : midpoint(t);
        WORLD(qw_input_set(t->world,"probe.bit",1+(t->point>>31)));
    }
    if (audit) {
        t->parity=0;
        for (unsigned i=0; i<r->n; i++) t->parity^=r->x[i];
        WORLD(qw_input_set(t->world,"parity.bit",1+(t->parity>>31)));
    }
    *d=sample_selected(&t->stream,demand,false);
    t->changes+=d->count;
    qw_changes_discard(t->world,UINT64_MAX);
    size_t bytes=retained(t);
    if (bytes<t->minbytes) t->minbytes=bytes;
    return true;
}

/* Reference uses a separate edge loop with explicit equal-and-opposite
 * transfers. It never trusts a cached total, a log or an inferred cone. */
void ring_reference(Oracle *o, unsigned n, unsigned g, Input u, bool leak)
{
    for (unsigned i=0; i<n; i++) {
        uint64_t x=o->x[i];
        o->y[i]=(uint32_t)(g*x+(uint64_t)(i+1)*u.a+u.b+(leak ? x*x : 0));
    }
    for (unsigned i=0; i<n; i++) {
        unsigned next=i+1==n ? 0 : i+1;
        uint32_t transfer=(uint32_t)((uint64_t)g*o->x[i]*o->x[next]);
        o->y[i]-=transfer;
        o->y[next]+=transfer;
    }
    uint32_t *p=o->x;
    o->x=o->y;
    o->y=p;
}

static void verify(Trial *t, Oracle *o, uint64_t demand, const Input *u, bool leak)
{
    Frame d;
    CHECK(publish(t,demand,u,leak,&d));
    const Fixture *f=t->f;
    unsigned n=t->r.n;
    if (u) ring_reference(o,n,t->r.g,*u,leak);
    uint32_t sum=0, high=0;
    for (unsigned i=0; i<n; i++) {
        sum+=o->x[i];
        high+=o->x[i]>>31;
    }
    CHECK(t->r.sum==sum && d.time==qw_now(t->world));
    if (t->method==STRIP) CHECK(t->r.x[H-1]==o->x[n/2]);
    else if (!t->r.len) CHECK(!memcmp(o->x,t->r.x,n*sizeof *o->x));
    if (demand & key(f->detail)) CHECK(t->point==o->x[n/2]);
    bool fine=t->method==EAGER || t->method==STRIP || leak || (demand & (key(f->detail)|key(f->audit)));
    verify_delta(f,&d,&t->replica,&t->count,fine,demand,sum>>31,o->x[n/2]>>31,high&1);
}

/* Does adding separate single-site effects recover a simultaneous edit?
 * For F(l,x,r)=g*x*(1+l-r), the omitted mixed term is g*dx*(dl-dr).
 * Test with genuine retractions as well as additions in the word ring. */
static void differences(void)
{
    const uint32_t values[]={0,1,1u<<30,UINT32_MAX};
    Input u={0,0};
    unsigned cases=0, wrong=0, visible=0;
    for (unsigned g=1; g<=2; g++)
    for (unsigned a=0; a<64; a++) for (unsigned b=0; b<64; b++) {
        uint32_t l=values[a/16], x=values[a/4%4], r=values[a%4];
        uint32_t L=values[b/16], X=values[b/4%4], R=values[b%4];
        uint32_t old=update(l,x,r,g,u,0), exact=update(L,X,R,g,u,0);
        uint32_t separate=old+(update(L,x,r,g,u,0)-old)
                             +(update(l,X,r,g,u,0)-old)
                             +(update(l,x,R,g,u,0)-old);
        uint32_t mixed=g*(X-x)*((L-l)-(R-r));
        CHECK(separate+mixed==exact);
        cases++;
        wrong+=separate!=exact;
        visible+=(separate>>31)!=(exact>>31);
    }
    CHECK(wrong && visible);
    printf("Nonlinear deltas: %u edits, %u wrong words and %u wrong high bits without mixed term, zero with it\n",
           cases,wrong,visible);
}

static void witnesses(void)
{
    /* Zero forcing, isolated unit. Equal totals, different locations. */
    for (unsigned g=1; g<=2; g++) {
        uint32_t a[4][6]={{0}};
        Oracle x={a[0],a[1]}, y={a[2],a[3]};
        x.x[3]=y.x[0]=g==2 ? 1u : 0x80000000u;
        for (unsigned i=0; i<31; i++) {
            ring_reference(&x,6,g,(Input){0},false);
            ring_reference(&y,6,g,(Input){0},false);
        }
        CHECK(x.x[3]==0x80000000u && !y.x[3]);
        ring_reference(&x,6,g,(Input){0},false);
        ring_reference(&y,6,g,(Input){0},false);
        CHECK((memcmp(x.x,y.x,sizeof a[0])==0)==(g==2));
    }
    /* With a local square source even the next public bit is ambiguous. */
    uint32_t a[4][6]={{0}};
    Oracle x={a[0],a[1]}, y={a[2],a[3]};
    y.x[0]=32768;
    y.x[1]=0u-32768;
    ring_reference(&x,6,2,(Input){0},true);
    ring_reference(&y,6,2,(Input){0},true);
    uint32_t sx=0,sy=0;
    for (unsigned i=0; i<6; i++) { sx+=x.x[i]; sy+=y.x[i]; }
    CHECK(!sx && sy==0x80000000u);
    printf("Witnesses: gain 2 needs 32 steps, gain 1 retains the seed, square source breaks total closure\n");
}

static void sweep(const Fixture *f)
{
    unsigned revisions=0, changes=0, switches=0;
    const unsigned sizes[]={5,64,131};
    for (unsigned j=0; j<3; j++) for (unsigned g=1; g<=2; g++)
    for (Method m=EAGER; m<=LOCAL; m++) {
        unsigned n=sizes[j];
        uint32_t seed=277, x[131], y[131];
        for (unsigned i=0; i<n; i++) x[i]=draw(&seed);
        Oracle o={x,y};
        Trial t;
        begin(&t,f,m,n,g,x);
        uint64_t total=key(f->total), point=total|key(f->detail);
        for (unsigned i=0; i<97; i++) {
            Input u=command(&seed);
            verify(&t,&o,m==DEFER ? total : point,&u,false);
        }
        if (m!=EAGER) {
            CHECK(t.discarded==(g==2) && t.flushes==(g==1 ? 3u : 0u));
            CHECK((t.r.x==NULL)==(g==2));
        }
        /* Change the law while fully coarse. Force full recovery before
         * applying the first command that can expose hidden variation. */
        verify(&t,&o,total,NULL,false);
        Input u=command(&seed);
        verify(&t,&o,total,&u,true);
        CHECK(!t.r.len && t.fine);
        for (unsigned a=0; a<32; a++) for (unsigned b=0; b<32; b++) {
            u=command(&seed);
            verify(&t,&o,a,&u,false);
            verify(&t,&o,b,NULL,false);
            u=command(&seed);
            verify(&t,&o,a,&u,(a+b)%11==0);
        }
        verify(&t,&o,31,NULL,false);
        revisions+=t.replica.revision;
        changes+=t.changes;
        switches+=t.switches;
        end(&t);
    }
    printf("Nonlinear: %u revisions, %u changed keys, %u switches, every demand pair across 18 runs\n",
           revisions,changes,switches);
}

static void fixed(const Fixture *f)
{
    uint32_t x[131]={0}, y[131], seed=384;
    Oracle o={x,y};
    Trial t;
    for (unsigned i=0; i<131; i++) x[i]=draw(&seed);
    begin(&t,f,STRIP,131,2,x);
    for (unsigned i=0; i<512; i++) {
        Input u=command(&seed);
        uint64_t demand=(i%32)&~key(f->audit);
        verify(&t,&o,demand,&u,false);
        Frame d;
        CHECK(!publish(&t,31,&u,false,&d));
        CHECK(!publish(&t,demand,&u,true,&d));
        CHECK(t.stream.last.revision==i+1);
    }
    end(&t);
    printf("Fixed strip: 512 midpoint checks, rejected parity and nonconservative changes before publication\n");
}

enum { STEPS=1024, REPS=5, LATENCY=101 };
typedef struct { unsigned n,g,point,audit,leak; } Schedule;

static double micros(void)
{
    struct timespec ts;
    CHECK(!clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&ts));
    return ts.tv_sec*1e6+ts.tv_nsec/1000.;
}

static int compare_time(const void *a, const void *b)
{
    double x=*(const double *)a, y=*(const double *)b;
    return (x>y)-(x<y);
}

static const char *names[]={"eager","defer","local","strip"};

static void measure(const Fixture *f, Schedule s)
{
    unsigned n=s.n;
    uint32_t seed=1337;
    uint32_t *x=malloc(n*sizeof *x);
    Oracle o={malloc(n*sizeof *x),malloc(n*sizeof *x)};
    CHECK(x && o.x && o.y);
    for (unsigned i=0; i<n; i++) x[i]=draw(&seed);
    Input commands[STEPS];
    uint64_t demand[STEPS];
    bool leak[STEPS];
    for (unsigned i=0; i<STEPS; i++) {
        commands[i]=command(&seed);
        demand[i]=key(f->total);
        if (s.point && (i+1)%s.point==0) demand[i]|=key(f->detail);
        if (s.audit && (i+1)%s.audit==0) demand[i]|=key(f->audit);
        leak[i]=s.leak && (i+1)%s.leak==0;
    }
    int methods=(s.g==2 && !s.leak && !s.audit) ? 4 : 3;
    double times[4][REPS];
    unsigned changes[4];
    /* Verify each timed workload independently, including one untimed
     * request for the whole ring after the final measured endpoint. */
    for (int m=0; m<methods; m++) {
        Trial t;
        memcpy(o.x,x,n*sizeof *x);
        begin(&t,f,m,n,s.g,x);
        for (unsigned i=0; i<STEPS; i++) verify(&t,&o,demand[i],&commands[i],leak[i]);
        changes[m]=t.changes;
        CHECK(t.changes==changes[0]);
        if (m!=STRIP) verify(&t,&o,31,NULL,false);
        end(&t);
    }
    for (int rep=0; rep<REPS; rep++) for (int j=0; j<methods; j++) {
        int m=(j+rep)%methods;
        Trial t;
        begin(&t,f,m,n,s.g,x);
        double start=micros();
        for (unsigned i=0; i<STEPS; i++) {
            Frame d;
            CHECK(publish(&t,demand[i],&commands[i],leak[i],&d));
            CHECK(apply_frame(&t.replica,&d));
        }
        times[m][rep]=(micros()-start)/STEPS;
        CHECK(t.changes==changes[m] && t.replica.revision==STEPS);
        if (rep==REPS-1) {
            qsort(times[m],REPS,sizeof(double),compare_time);
            printf("n=%u gain=%u point=%u audit=%u leak=%u method=%s steps=%u switches=%u changes=%u passes=%u cells=%llu flushes=%u min_bytes=%zu peak_bytes=%zu us=%.3f low=%.3f high=%.3f\n",
                   n,s.g,s.point,s.audit,s.leak,names[m],STEPS,t.switches,t.changes,t.passes,
                   (unsigned long long)t.cells,t.flushes,t.minbytes,t.maxbytes,
                   times[m][REPS/2],times[m][0],times[m][REPS-1]);
        }
        if (m!=STRIP) {
            recover_ring(&t);
            CHECK(!memcmp(t.r.x,o.x,n*sizeof *x));
        }
        end(&t);
    }
    free(o.x);
    free(o.y);
    free(x);
}

/* Isolate the cost of a single widening. A fresh checkpoint at each
 * sample prevents dependence on the previous sample's demands. */
static void latency(const Fixture *f)
{
    enum { N=16384 };
    uint32_t *x=malloc(N*sizeof *x), seed=757;
    CHECK(x);
    for (unsigned i=0; i<N; i++) x[i]=draw(&seed);
    for (int audit=0; audit<=1; audit++) for (int m=0; m<=(audit ? LOCAL : STRIP); m++) {
        double times[LATENCY];
        seed=23;
        for (unsigned rep=0; rep<LATENCY; rep++) {
            Trial t;
            begin(&t,f,m,N,2,x);
            for (int i=0; i<64; i++) {
                Input u=command(&seed);
                Frame d;
                CHECK(publish(&t,key(f->total),&u,false,&d) && apply_frame(&t.replica,&d));
            }
            uint64_t demand=key(f->total)|key(audit ? f->audit : f->detail);
            Frame d;
            double before=micros();
            CHECK(publish(&t,demand,NULL,false,&d) && apply_frame(&t.replica,&d));
            times[rep]=micros()-before;
            end(&t);
        }
        qsort(times,LATENCY,sizeof(double),compare_time);
        printf("widen=%s method=%s median_us=%.3f p95_us=%.3f\n",
               audit ? "audit" : "point",names[m],times[50],times[95]);
    }
    free(x);
}

static void benchmark(const Fixture *f)
{
    const Schedule runs[]={
        {128,2,1,0,0}, {1024,2,1,0,0}, {16384,2,1,0,0},
        {16384,2,8,0,0}, {16384,2,64,0,0},
        {16384,2,0,8,0}, {16384,2,0,32,0}, {16384,2,0,128,0},
        {16384,2,8,128,0}, {16384,1,8,128,0},
        {16384,2,8,0,8}, {16384,2,8,0,128},
    };
    for (unsigned i=0; i<sizeof runs/sizeof *runs; i++) measure(f,runs[i]);
    latency(f);
}

void nonlinear(const Fixture *f, bool bench)
{
    differences();
    witnesses();
    sweep(f);
    fixed(f);
    if (bench) benchmark(f);
}
