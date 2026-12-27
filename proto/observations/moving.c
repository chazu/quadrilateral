#include "check.h"
#include "watch.h"
#include "ring.h"
#include "infer.h"
#include <time.h>

/* The host supplies positions, never clusters. A key denotes an observer
 * throughout its lifetime, including co-location and simultaneous swaps. */
enum { K=MAX_WATCH, OFF=UINT32_MAX };
typedef struct { unsigned at[K]; uint64_t active; Input u; bool advance; } Request;
typedef enum { FULL, SEPARATE, SHARED, REUSE, AUTO, METHODS } Method;
static const char *names[]={"full","separate","shared","reuse","auto"};
static uint64_t bit(unsigned i) { return UINT64_C(1)<<i; }

typedef struct { unsigned lo,hi; } Span;
typedef struct { unsigned count; Span v[K+1]; } Row;
typedef struct { unsigned count, p[K]; } Points;

static void sort_points(Points *p, const Request *q)
{
    p->count=0;
    for (unsigned i=0; i<K; i++) if (q->active & bit(i)) {
        unsigned j=p->count++, x=q->at[i];
        while (j && p->p[j-1]>x) {
            p->p[j]=p->p[j-1];
            j--;
        }
        p->p[j]=x;
    }
}

static inline void insert(Row *s, unsigned lo, unsigned hi)
{
    if (s->count && s->v[s->count-1].hi>=lo) {
        if (s->v[s->count-1].hi<hi) s->v[s->count-1].hi=hi;
    } else s->v[s->count++]=(Span){lo,hi};
}

/* Sorted centers stay sorted at every radius. At the periodic seam only
 * the outermost wrapped pieces can extend the union. */
static void cover(Row *s, unsigned n, const Points *p, unsigned d)
{
    s->count=0;
    if (!p->count) return;
    if (2*d+1>=n) {
        insert(s,0,n);
        return;
    }
    unsigned first=p->p[0], last=p->p[p->count-1];
    if (last+d>=n) insert(s,0,last+d+1-n);
    for (unsigned j=0; j<p->count; j++) {
        unsigned x=p->p[j];
        insert(s,x>d ? x-d : 0,x+d<n ? x+d+1 : n);
    }
    if (first<d) insert(s,n+first-d,n);
}

/* One gap of length b contributes min(b,2*d+1) cells on row d.
 * Sum the odd prefix in closed form. Duplicates contribute zero. */
static unsigned area(unsigned n, const Points *p, unsigned h)
{
    unsigned total=0;
    for (unsigned i=0; i<p->count; i++) {
        unsigned b=(i+1<p->count ? p->p[i+1] : p->p[0]+n)-p->p[i];
        unsigned k=b/2;
        if (k>h) k=h;
        total+=k*k+(h-k)*b;
    }
    return total;
}

/* A single surviving offset translates a point, it does not widen
 * the cone. For multi-tap rules take a conservative symmetric cover. */
static Law baseline;

static unsigned radius(const Law *l)
{
    return (l->deps & (l->deps-1)) ? l->radius : 0;
}

static void law_cover(Row *s, unsigned n, const Points *p, unsigned d, const Law *l)
{
    unsigned r=radius(l);
    if (r || !l->radius) { cover(s,n,p,r*d); return; }
    int offset=(l->deps & ((1u<<RADIUS)-1)) ? -(int)l->radius : (int)l->radius;
    unsigned shift=(unsigned)((int)n+(int)d*offset%(int)n)%n;
    s->count=0;
    for (unsigned pass=0; pass<2; pass++)
        for (unsigned i=0; i<p->count; i++) {
            unsigned x=p->p[i]+shift;
            if ((pass==0 && x>=n) || (pass==1 && x<n)) insert(s,x%n,x%n+1);
        }
}

static unsigned law_area(const Law *l, unsigned n, const Points *p, unsigned h)
{
    unsigned r=radius(l);
    if (r==1) return area(n,p,h);
    unsigned total=0;
    for (unsigned i=0; i<p->count; i++) {
        unsigned b=(i+1<p->count ? p->p[i+1] : p->p[0]+n)-p->p[i];
        for (unsigned d=0; d<h; d++) total+=b<2*d*r+1 ? b : 2*d*r+1;
    }
    return total;
}

typedef struct {
    const Law *law;
    unsigned n,t;
    Method method;
    const uint32_t *initial;
    uint32_t *zero, *rows;
    Row *valid;
    Input log[H];
    uint64_t cells, reused, full_ticks, rebuilds;
    unsigned switches, credit;
    bool dense, cache;
    Request last;
} Engine;

static void init(Engine *e, unsigned n, const uint32_t *initial, Method m, const Law *law)
{
    CHECK(!law->error && law->horizon<=H);
    if (!law->horizon) m=FULL;
    if (m==SEPARATE) CHECK(law->specialized);
    *e=(Engine){.law=law,.n=n,.initial=initial,.method=m,.dense=m==FULL};
    e->cache=m==REUSE;
    e->zero=calloc(n,sizeof(uint32_t));
    e->rows=calloc(((m==REUSE || m==AUTO) ? H : 2)*n,sizeof(uint32_t));
    if (m==REUSE || m==AUTO) e->valid=calloc(H,sizeof(Row));
    CHECK(e->rows && e->zero && ((m!=REUSE && m!=AUTO) || e->valid));
}

static void destroy(Engine *e)
{
    free(e->rows);
    free(e->zero);
    free(e->valid);
}

static inline void range(const Law *law, uint32_t *restrict y, const uint32_t *restrict x,
                         unsigned n, unsigned lo, unsigned hi, Input u)
{
    if (!law->specialized) {
        for (unsigned i=lo; i<hi; i++) y[i]=law_eval(law,x,n,i,u);
        return;
    }
    if (!lo) {
        y[0]=update(x[n-1],x[0],x[1],2,u,0);
        lo++;
    }
    unsigned stop=hi-(hi==n);
    for (unsigned i=lo; i<stop; i++) y[i]=update(x[i-1],x[i],x[i+1],2,u,i);
    if (hi==n) y[n-1]=update(x[n-2],x[n-1],x[0],2,u,n-1);
}

/* A cell computed for an earlier observation at this absolute time is
 * at least as precise as the current replay needs. Subtract its interval.
 * Forget cached cells outside the current cover to bound fragmentation. */
static void fill(Engine *e, uint32_t *y, const uint32_t *x, Input u,
                 const Row *need, Row *have)
{
    unsigned j=0;
    for (unsigned i=0; i<need->count; i++) {
        unsigned l=need->v[i].lo, h=need->v[i].hi;
        while (have && j<have->count && have->v[j].lo<h) {
            Span v=have->v[j];
            if (v.hi<=l) { j++; continue; }
            if (l<v.lo) {
                range(e->law,y,x,e->n,l,v.lo,u);
                e->cells+=v.lo-l;
                l=v.lo;
            }
            unsigned end=v.hi<h ? v.hi : h;
            e->reused+=end-l;
            l=end;
            if (l==h) break;
            j++;
        }
        if (l<h) {
            range(e->law,y,x,e->n,l,h,u);
            e->cells+=h-l;
        }
    }
    if (have) {
        have->count=need->count;
        memcpy(have->v,need->v,need->count*sizeof(Span));
    }
}

static uint32_t independent(Engine *e, unsigned center, unsigned h)
{
    CHECK(e->n && h<=H);
    unsigned n=e->n, start=(center+n-h%n)%n;
    uint32_t row[2*H+1]={0};
    unsigned lane[2*H+1]={0};
    for (unsigned i=0; i<=2*h; i++) {
        lane[i]=(start+i)%n;
        row[i]=e->t>e->law->horizon ? 0 : e->initial[lane[i]];
    }
    for (unsigned j=0; j<h; j++) {
        Input u=e->log[(e->t-h+j)%H];
        for (unsigned i=1; i<2*(h-j); i++)
            row[i-1]=update(row[i-1],row[i],row[i+1],2,u,lane[i+j]);
    }
    e->cells+=h*h;
    return row[0];
}

static const uint32_t *replay(Engine *e, const Points *p, unsigned h, bool continuous)
{
    unsigned n=e->n, slots=e->cache ? H : 2;
    const uint32_t *x=e->t>e->law->horizon ? e->zero : e->initial;
    if (continuous) x=e->t==1 ? e->initial : e->rows+((e->t-1)%2)*n;
    for (unsigned d=h; d>0; d--) {
        unsigned t=e->t-d+1;
        uint32_t *y=e->rows+(t%slots)*n;
        Input u=e->log[(t-1)%H];
        if (!p) {
            range(e->law,y,x,n,0,n,u);
            e->cells+=n;
        } else {
            Row need;
            law_cover(&need,n,p,d-1,e->law);
            fill(e,y,x,u,&need,e->cache ? &e->valid[t%H] : NULL);
        }
        x=y;
    }
    return x;
}

/* Forecast work in equivalent stencil updates. Constants are engineering
 * estimates from the initial static-policy sweep, not semantic limits.
 * The selector sees current and previous requests, never trajectory labels. */
static bool choose(Engine *e, const Points *p, const Request *q, unsigned h)
{
    unsigned depth=e->law->horizon;
    unsigned work=law_area(e->law,e->n,p,depth);
    unsigned groups=(work+depth*depth-1)/(depth*depth);
    unsigned shared=work+depth*(6+3*p->count+6*groups);
    unsigned cached=depth*(36+3*p->count+10*groups);
    if (e->t>1) for (unsigned i=0; i<K; i++) if (q->active & bit(i)) {
        unsigned d=depth;
        if (e->last.active & bit(i)) {
            unsigned a=q->at[i], b=e->last.at[i];
            d=a>b ? a-b : b-a;
            if (d>e->n-d) d=e->n-d;
        }
        if (d>2) cached+=depth*(d>depth ? depth : d-2);
    }
    e->last=*q;
    bool reuse=cached<shared;
    unsigned cost=!p->count ? 0 : reuse ? cached : shared;
    bool dense=e->dense;
    if (dense) {
        /* Leave only when the projected advantage is substantial. */
        if (cost*4<3*e->n) dense=false;
    } else if (cost<=e->n) {
        e->credit=0;
    } else {
        /* Wait until accumulated excess can pay for reconstruction. */
        e->credit+=cost-e->n;
        if (e->t==1 || e->credit>=h*e->n) dense=true;
    }
    if (dense) e->credit=0;
    if (e->cache && (!reuse || dense))
        for (unsigned i=0; i<H; i++) e->valid[i].count=0;
    e->cache=reuse && !dense;
    return dense;
}

static void evaluate(Engine *e, const Request *q, uint32_t *values)
{
    if (q->advance) {
        e->log[e->t%H]=q->u;
        e->t++;
        if (e->valid) e->valid[e->t%H].count=0;
    }
    unsigned h=e->t<e->law->horizon ? e->t : e->law->horizon;
    Points p={0};
    if (e->method!=FULL && e->method!=SEPARATE) sort_points(&p,q);
    bool dense=e->dense;
    if (e->method==AUTO && q->advance) dense=choose(e,&p,q,h);
    const uint32_t *x=NULL;
    if (!e->t) x=e->initial;
    else if (dense) {
        if (!e->dense) {
            e->rebuilds++;
            x=replay(e,NULL,h,false);
        } else if (q->advance) x=replay(e,NULL,1,true);
        else x=e->rows+(e->t%2)*e->n;
        e->full_ticks+=q->advance;
    } else if (q->active && e->method!=SEPARATE) {
        x=replay(e,&p,h,false);
    }
    e->switches+=dense!=e->dense;
    e->dense=dense;
    for (unsigned i=0; i<K; i++) if (q->active & bit(i))
        values[i]=x ? x[q->at[i]] : independent(e,q->at[i],h);
}

/* Independent observation keys. Movement and truth are different
 * changes, delivered in one revision even if only one channel changes. */
typedef struct {
    Frame truth;
    unsigned count;
    struct { unsigned key, from, to; } moves[K];
} Packet;
typedef struct { View truth; unsigned at[K]; } Replica;
typedef struct {
    Stream stream;
    Replica replica;
    unsigned at[K];
    int count;
    uint64_t moves, changes, silent_moves;
} Bus;

static void open_bus(Bus *b, const Plan *plan)
{
    QWorld *w=NULL;
    QiOptions opts={0};
    WORLD(qi_instantiate(plan->ir,1,&opts,&w,NULL));
    WORLD(qw_run(w,0));
    *b=(Bus){0};
    CHECK(subscribe(&b->stream,plan,w));
    b->replica.truth=b->stream.last;
    for (unsigned i=0; i<K; i++) b->at[i]=b->replica.at[i]=OFF;
}

static bool accept(Replica *r, const Packet *p, unsigned n)
{
    if (p->count>K) return false;
    Replica next=*r;
    for (unsigned j=0; j<p->count; j++) {
        unsigned k=p->moves[j].key, to=p->moves[j].to;
        if (k>=K || (j && p->moves[j-1].key>=k) || next.at[k]!=p->moves[j].from ||
            to==next.at[k] || (to!=OFF && to>=n)) return false;
        next.at[k]=to;
    }
    for (unsigned k=0; k<K; k++)
        if ((next.at[k]!=OFF)!=!!(p->truth.enabled & bit(k))) return false;
    if (!apply_frame(&next.truth,&p->truth)) return false;
    *r=next;
    return true;
}

static void publish(Bus *b, const Request *q, const uint32_t *values, Packet *p)
{
    const Plan *plan=b->stream.last.plan;
    QWorld *w=b->stream.world;
    if (q->advance) WORLD(qw_run(w,qw_now(w)+1));
    p->count=0;
    for (unsigned i=0; i<K; i++) {
        unsigned at=q->active & bit(i) ? q->at[i] : OFF;
        if (b->at[i]!=at) {
            unsigned j=p->count++;
            p->moves[j].key=i;
            p->moves[j].from=b->at[i];
            p->moves[j].to=at;
            b->at[i]=at;
        }
        if (at==OFF) continue;
        const char *old=b->stream.last.values[i].symbol;
        unsigned high=values[i]>>31;
        if (old && (old[0]=='t')==high) continue;
        WORLD(qw_input_set(w,plan->ir->cells[plan->watch[i].index].path,1+high));
    }
    p->truth=sample_selected(&b->stream,q->active,false);
    qw_changes_discard(w,UINT64_MAX);
    b->moves+=p->count;
    b->changes+=p->truth.count;
}

/* Full read, independent of the sparse computation, previous answers
 * and dirty markings. Also maintain a count from signed events alone. */
static void check_packet(Bus *b, const Request *q, const uint32_t *x,
                         const uint32_t *v, const Packet *p, unsigned n)
{
    const Frame *d=&p->truth;
    unsigned j=0,k=0;
    int total=0;
    CHECK(d->enabled==q->active && d->time==b->replica.truth.time+q->advance);
    for (unsigned i=0; i<K; i++) {
        const char *old=b->replica.truth.values[i].symbol;
        unsigned at=q->active & bit(i) ? q->at[i] : OFF;
        const char *value=NULL;
        if (at!=OFF) {
            CHECK(v[i]==x[at]);
            value=x[at]>>31 ? "true" : "false";
            total+=x[at]>>31;
        }
        bool same=old && value && !strcmp(old,value);
        if (at!=b->replica.at[i]) {
            CHECK(k<p->count && p->moves[k].key==i && p->moves[k].to==at &&
                  p->moves[k].from==b->replica.at[i]);
            b->silent_moves+=same;
            k++;
        }
        if (same || (!old && !value)) continue;
        CHECK(j<d->count && d->pair[j].key==i);
        const char *del=d->pair[j].remove.symbol, *add=d->pair[j].add.symbol;
        CHECK(old ? del && !strcmp(old,del) : !del);
        CHECK(value ? add && !strcmp(value,add) : !add);
        b->count+=(add && !strcmp(add,"true"))-(del && !strcmp(del,"true"));
        j++;
    }
    CHECK(j==d->count && k==p->count && total==b->count);
    if (p->count) {
        Packet bad=*p;
        bad.moves[p->count-1].from^=1;
        CHECK(!accept(&b->replica,&bad,n));
    }
    CHECK(accept(&b->replica,p,n) && !accept(&b->replica,p,n));
    for (unsigned i=0; i<K; i++) {
        unsigned at=b->replica.at[i];
        const char *s=b->replica.truth.values[i].symbol;
        if (q->active & bit(i))
            CHECK(at==q->at[i] && s && !strcmp(s,x[at]>>31 ? "true":"false"));
        else CHECK(at==OFF && !s);
    }
}

typedef enum { CLUSTER, SPREAD, RANDOM, SPLIT, BURSTS, CHURN } Motion;
typedef struct { unsigned n, count; Motion motion; } Case;
static const char *paths[]={"cluster","spread","random","split","bursts","churn"};

static void generate(Case c, unsigned len, Request *requests, uint32_t *x)
{
    uint32_t seed=319, pos=773;
    for (unsigned i=0; i<c.n; i++) x[i]=draw(&seed);
    for (unsigned t=0; t<len; t++) {
        Request *q=&requests[t];
        *q=(Request){.u=command(&seed),.advance=true,.active=bit(c.count)-1};
        unsigned phase=c.motion==BURSTS ? 8 : 128;
        bool spread=c.motion==SPREAD ||
                    ((c.motion==SPLIT || c.motion==BURSTS) && (t/phase)%2);
        for (unsigned i=0; i<c.count; i++) {
            unsigned base=spread ? i*c.n/c.count : i;
            unsigned wobble=(t/(i+1)+i)%5;
            bool jump=c.motion==RANDOM || (c.motion==CHURN && (t/phase)%2);
            q->at[i]=jump ? draw(&pos)%c.n : (c.n-9+t+base+wobble)%c.n;
        }
    }
}

/* Check geometric work independently of the interval code, including
 * wrap, empty sets and rings smaller than the stencil footprint. */
static void geometry(void)
{
    for (unsigned n=3; n<=10; n++) for (unsigned mask=0; mask<bit(n); mask++) {
        Points p={0};
        for (unsigned i=0; i<n; i++) if (mask & bit(i)) p.p[p.count++]=i;
        unsigned total=0;
        for (unsigned d=0; d<H; d++) {
            Row s;
            cover(&s,n,&p,d);
            for (unsigned i=0; i<n; i++) {
                bool expected=false;
                for (unsigned j=0; j<p.count; j++) {
                    unsigned dist=(i+n-p.p[j])%n;
                    expected|=dist<=d || n-dist<=d;
                }
                unsigned hits=0;
                for (unsigned j=0; j<s.count; j++) hits+=s.v[j].lo<=i && i<s.v[j].hi;
                CHECK(hits==expected);
                total+=expected;
            }
            CHECK(total==area(n,&p,d+1));
        }
    }
}

typedef struct {
    uint64_t cells, reused, dense, rebuilds, changes, moves, silent;
    unsigned switches;
} Stats;

static Stats check_run(const Plan *plan, Case c, const Request *requests, unsigned len,
                       const uint32_t *x, Method m)
{
    Oracle o={malloc(c.n*sizeof *x),malloc(c.n*sizeof *x)};
    CHECK(o.x && o.y);
    memcpy(o.x,x,c.n*sizeof *x);
    Engine e;
    init(&e,c.n,x,m,&baseline);
    Bus b;
    open_bus(&b,plan);
    for (unsigned i=0; i<len; i++) {
        const Request *q=&requests[i];
        if (q->advance) ring_reference(&o,c.n,2,q->u,false);
        uint32_t values[K];
        uint64_t before=e.cells+e.reused;
        evaluate(&e,q,values);
        if (m==SHARED || m==REUSE) {
            Points p;
            sort_points(&p,q);
            CHECK(e.cells+e.reused-before==area(c.n,&p,e.t<H ? e.t:H));
        }
        if (e.dense && e.t) CHECK(!memcmp(o.x,e.rows+(e.t%2)*c.n,c.n*sizeof *x));
        Packet packet;
        publish(&b,q,values,&packet);
        check_packet(&b,q,o.x,values,&packet,c.n);
    }
    Stats result={e.cells,e.reused,e.full_ticks,e.rebuilds,b.changes,b.moves,b.silent_moves,e.switches};
    destroy(&e);
    qw_free(b.stream.world);
    free(o.x);
    free(o.y);
    return result;
}

/* Compare a generated plan with the source relation at every boundary.
 * A missing horizon forces full state even when reuse was requested. */
void check_inferred(const Plan *plan, Front *f, const Law *law)
{
    enum { N=97, LEN=129 };
    uint32_t x[N], y[N], initial[N];
    Oracle o={x,y};
    Request req[LEN];
    generate((Case){N,5,CLUSTER},LEN,req,initial);
    memcpy(x,initial,sizeof x);
    Engine e;
    init(&e,N,initial,REUSE,law);
    Bus b;
    open_bus(&b,plan);
    unsigned advances=0;
    for (unsigned j=0; j<LEN; j++) {
        Request *q=&req[j];
        q->advance=j%13!=0;
        if (j%17==0) q->active=0;
        if (j%5==0) q->at[0]=N-1;
        if (q->advance) {
            law_reference(f,law,&o,N,q->u);
            advances++;
        }
        uint32_t values[K];
        uint64_t before=e.cells+e.reused;
        evaluate(&e,q,values);
        CHECK(e.dense==!law->horizon);
        if (e.dense && e.t) CHECK(!memcmp(o.x,e.rows+(e.t%2)*N,sizeof x));
        if (!e.dense) {
            Points p;
            sort_points(&p,q);
            unsigned h=e.t<law->horizon ? e.t : law->horizon;
            CHECK(e.cells+e.reused-before==law_area(law,N,&p,h));
        }
        Packet packet;
        publish(&b,q,values,&packet);
        check_packet(&b,q,o.x,values,&packet,N);
    }
    printf("  execution=%s revisions=%d cells=%llu full=%u changes=%llu\n",
           e.dense ? "continuous":"replay",LEN,(unsigned long long)e.cells,
           advances*N,(unsigned long long)b.changes);
    destroy(&e);
    qw_free(b.stream.world);
}

/* Location-only swaps, partial departure, missed delivery, snapshot
 * replacement and reactivation, all at the same world time. */
static void crossing(const Plan *p)
{
    Bus b;
    open_bus(&b,p);
    uint32_t x[]={1,2,0x80000000u}, v[K]={1,2};
    Request q={.active=3,.at={0,1}};
    Packet d;
    publish(&b,&q,v,&d);
    check_packet(&b,&q,x,v,&d,3);
    Replica slow=b.replica;
    q.at[0]=1; q.at[1]=0;
    v[0]=2; v[1]=1;
    publish(&b,&q,v,&d);
    CHECK(!d.truth.count && d.count==2);
    check_packet(&b,&q,x,v,&d,3);
    q.at[0]=q.at[1]=2;
    v[0]=v[1]=x[2];
    publish(&b,&q,v,&d);
    CHECK(!accept(&slow,&d,3));
    check_packet(&b,&q,x,v,&d,3);
    slow=b.replica;
    q.active=1;
    publish(&b,&q,v,&d);
    CHECK(d.truth.count==1 && d.count==1 && accept(&slow,&d,3));
    check_packet(&b,&q,x,v,&d,3);
    q.active=3;
    publish(&b,&q,v,&d);
    CHECK(d.truth.count==1 && d.count==1 && accept(&slow,&d,3));
    check_packet(&b,&q,x,v,&d,3);
    qw_free(b.stream.world);
}

/* A speed-one track reuses the entire narrower cone at the previous
 * time. The advancing tip costs one, the other H-1 layers cost two each. */
static void steady(void)
{
    enum { N=127 };
    uint32_t x[N], y[N], initial[N], seed=23;
    for (unsigned i=0; i<N; i++) initial[i]=x[i]=draw(&seed);
    Oracle o={x,y};
    Engine e;
    init(&e,N,initial,REUSE,&baseline);
    for (unsigned t=1; t<=4*N; t++) {
        Request q={.active=3,.advance=true,.u=command(&seed)};
        q.at[0]=q.at[1]=t%N;
        uint32_t result[K];
        uint64_t before=e.cells;
        evaluate(&e,&q,result);
        ring_reference(&o,N,2,q.u,false);
        CHECK(result[0]==result[1] && result[0]==o.x[t%N]);
        CHECK(e.cells-before==2*(t<H ? t:H)-1);
    }
    destroy(&e);
}

static void stress(const Plan *p)
{
    enum { LEN=512 };
    unsigned sizes[]={5,67,4096,16384};
    uint64_t changes=0, moves=0, silent=0, revisions=0, switches=0;
    for (unsigned i=0; i<sizeof sizes/sizeof *sizes; i++) {
        Case c={sizes[i],K,SPLIT};
        uint32_t *x=malloc(c.n*sizeof *x);
        Request *req=malloc(LEN*sizeof *req);
        CHECK(x && req);
        generate(c,LEN,req,x);
        uint32_t seed=3;
        for (unsigned j=0; j<LEN; j++) {
            Request *q=&req[j];
            if (j%7==0) q->advance=false;
            if (j%23==0) q->active=0;
            else if (j%4==0) q->active=draw(&seed);
            if (j%13==0) for (unsigned k=0; k<K; k++) q->at[k]=draw(&seed)%c.n;
            if (j%11==0) for (unsigned k=0; k<K; k++) q->at[k]=0;
        }
        for (Method m=FULL; m<METHODS; m++) {
            Stats s=check_run(p,c,req,LEN,x,m);
            if (m==FULL) {
                revisions+=LEN;
                changes+=s.changes;
                moves+=s.moves;
                silent+=s.silent;
            }
            switches+=s.switches;
        }
        free(req);
        free(x);
    }
    CHECK(switches && silent);
    printf("Moving: %llu revisions x %d policies, %llu truth changes, %llu moves/adds/drops, %llu moves with unchanged truth, %llu policy switches\n",
           (unsigned long long)revisions,METHODS,(unsigned long long)changes,(unsigned long long)moves,
           (unsigned long long)silent,(unsigned long long)switches);
}

enum { STEPS=512, TRIALS=5 };
static double micros(void)
{
    struct timespec ts;
    CHECK(clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&ts)==0);
    return ts.tv_sec*1e6+ts.tv_nsec/1000.;
}

static int order(const void *a, const void *b)
{
    double x=*(const double *)a,y=*(const double *)b;
    return (x>y)-(x<y);
}

static double timed(const Plan *plan, Case c, const Request *q, const uint32_t *x,
                    Method m, bool deliver, const Stats *expected, uint64_t *digest)
{
    Engine e;
    init(&e,c.n,x,m,&baseline);
    Bus b;
    if (deliver) open_bus(&b,plan);
    uint64_t sum=0;
    double start=micros();
    for (unsigned i=0; i<STEPS; i++) {
        uint32_t values[K];
        evaluate(&e,q+i,values);
        for (unsigned j=0; j<c.count; j++) sum+=values[j];
        if (deliver) {
            Packet packet;
            publish(&b,q+i,values,&packet);
            CHECK(accept(&b.replica,&packet,c.n));
        }
    }
    double elapsed=micros()-start;
    if (!*digest) *digest=sum;
    CHECK(sum==*digest && e.cells==expected->cells);
    if (deliver) {
        CHECK(b.changes==expected->changes && b.moves==expected->moves);
        qw_free(b.stream.world);
    }
    destroy(&e);
    return elapsed/STEPS;
}

static void measure(const Plan *plan, Case c)
{
    uint32_t *x=malloc(c.n*sizeof *x);
    Request *q=malloc(STEPS*sizeof *q);
    CHECK(x && q);
    generate(c,STEPS,q,x);
    Stats stats[METHODS];
    for (Method m=FULL; m<METHODS; m++) {
        stats[m]=check_run(plan,c,q,STEPS,x,m);
        CHECK(stats[m].changes==stats[FULL].changes && stats[m].moves==stats[FULL].moves);
    }
    double times[METHODS][2][TRIALS];
    uint64_t digest=0;
    for (unsigned t=0; t<TRIALS; t++) for (unsigned j=0; j<METHODS; j++) {
        Method m=(t+j)%METHODS;
        for (int mode=0; mode<2; mode++)
            times[m][mode][t]=timed(plan,c,q,x,m,mode,&stats[m],&digest);
    }
    for (Method m=FULL; m<METHODS; m++) {
        for (unsigned j=0; j<2; j++) qsort(times[m][j],TRIALS,sizeof(double),order);
        Stats s=stats[m];
        printf("n=%u observers=%u motion=%s method=%s steps=%u cells=%llu reused=%llu dense=%llu switches=%u rebuilds=%llu truths=%llu moves=%llu compute_us=%.3f total_us=%.3f low=%.3f high=%.3f\n",
               c.n,c.count,paths[c.motion],names[m],STEPS,(unsigned long long)s.cells,
               (unsigned long long)s.reused,(unsigned long long)s.dense,s.switches,
               (unsigned long long)s.rebuilds,(unsigned long long)s.changes,(unsigned long long)s.moves,
               times[m][0][TRIALS/2],times[m][1][TRIALS/2],times[m][1][0],times[m][1][TRIALS-1]);
    }
    fflush(stdout);
    free(x);
    free(q);
}

/* A separate latency pass measures entry to continuous evaluation,
 * including the recovery which a mean per-tick cost can obscure. */
static void transition_latency(const Plan *plan)
{
    Case c={16384,K,CHURN};
    uint32_t *x=malloc(c.n*sizeof *x);
    Request *q=malloc(STEPS*sizeof *q);
    CHECK(x && q);
    generate(c,STEPS,q,x);
    double entering[64], steady[64];
    unsigned hits=0;
    for (unsigned trial=0; trial<16; trial++) {
        Engine e;
        init(&e,c.n,x,AUTO,&baseline);
        Bus b;
        open_bus(&b,plan);
        bool sample=false;
        for (unsigned i=0; i<STEPS; i++) {
            uint32_t v[K];
            Packet packet;
            bool was=e.dense;
            double t=micros();
            evaluate(&e,q+i,v);
            publish(&b,q+i,v,&packet);
            CHECK(accept(&b.replica,&packet,c.n));
            double elapsed=micros()-t;
            if (sample && e.dense) steady[hits++]=elapsed;
            sample=!was && e.dense;
            if (sample) {
                CHECK(hits<64);
                entering[hits]=elapsed;
            }
        }
        destroy(&e);
        qw_free(b.stream.world);
    }
    CHECK(hits>0);
    qsort(entering,hits,sizeof(double),order);
    qsort(steady,hits,sizeof(double),order);
    printf("transition pairs=%u entry_us=%.3f next_us=%.3f\n",hits,entering[hits/2],steady[hits/2]);
    free(x);
    free(q);
}

static void benchmark(const Plan *plan)
{
    for (unsigned n=4096; n<=16384; n*=4) {
        for (unsigned k=1; k<=K; k*=2) {
            measure(plan,(Case){n,k,SPREAD});
            if (k>1) measure(plan,(Case){n,k,CLUSTER});
        }
        for (unsigned k=4; k<=K; k*=2) measure(plan,(Case){n,k,RANDOM});
        measure(plan,(Case){n,K,CHURN});
        measure(plan,(Case){n,K,SPLIT});
        measure(plan,(Case){n,K,BURSTS});
    }
    /* Sizes and counts held out from selector calibration. */
    for (unsigned k=3; k<=24; k*=2) {
        measure(plan,(Case){8192,k,SPREAD});
        measure(plan,(Case){8192,k,CLUSTER});
        measure(plan,(Case){8192,k,RANDOM});
    }
    transition_latency(plan);
}

void moving(bool bench)
{
    Buf src={0};
    for (unsigned i=0; i<K; i++)
        qf_buf_printf(&src,"s%02u: #Sensor\no%02u: #Moving & {path:\"s%02u.bit\"}\n",i,i,i);
    Front *front=load_source("proto/observations/moving.quad",src.s);
    qf_buf_free(&src);
    QiOptions opts={0};
    QIr *ir=qf_elaborate(front,&opts);
    if (!ir) diagnostics(front);
    Plan plan;
    CHECK(ir && compile_plan(front,ir,&plan) && plan.count==K);
    const char *name=getenv("QUAD_LAW_NAME");
    if (getenv("QUAD_INFER_ONLY") && name && *name) {
        const char *file=getenv("QUAD_LAW_FILE");
        bool ok=infer_one(&plan,file && *file ? file : "proto/observations/laws.quad",name);
        qi_free(ir);
        qf_free(front);
        if (!ok) exit(1);
        return;
    }
    Front *source=load_source("proto/observations/laws.quad",NULL);
    baseline=infer(source,"ring");
    CHECK(!baseline.error && baseline.specialized);
    if (!getenv("QUAD_MOVING_ONLY")) inference(&plan,source);
    qf_free(source);
    if (getenv("QUAD_INFER_ONLY")) {
        qi_free(ir);
        qf_free(front);
        return;
    }
    geometry();
    steady();
    crossing(&plan);
    stress(&plan);
    if (bench) benchmark(&plan);
    qi_free(ir);
    qf_free(front);
}
