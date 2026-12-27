#include "trajectory.h"
#include <time.h>

/* Observations at movement coordinates 0 through n-1. The upper
 * envelope can hit T wherever no observation rules it out. */
typedef struct { int lo,hi; } Sample;
typedef struct {
    int low_plus,low_minus,high_plus,high_minus,high_lower;
    bool valid;
} Bounds;
typedef struct { Bounds b; int local, least; } Node;
typedef struct { unsigned n; int level; Node *nodes; } Index;

static Bounds combine(Bounds l,Bounds r)
{
    return (Bounds){max(l.low_plus,r.low_plus),max(l.low_minus,r.low_minus),
                    min(l.high_plus,r.high_plus),min(l.high_minus,r.high_minus),
                    max(l.high_lower,r.high_lower),
                    l.valid && r.valid && l.low_plus<=r.high_plus && r.low_minus<=l.high_minus};
}

static void set_bounds(Index *p,unsigned i,Sample a)
{
    int t=(int)i;
    unsigned j=p->n+i;
    p->nodes[j].b=(Bounds){a.lo+t,a.lo-t,a.hi+t,a.hi-t,a.lo,a.lo<=a.hi};
    while ((j/=2)) p->nodes[j].b=combine(p->nodes[2*j].b,p->nodes[2*j+1].b);
}

/* Count all constraints that exclude a hit on each time interval.
 * The decomposition of an interval is the same on add and remove. */
static void range_add(Node *tree,unsigned j,int l,int r,int a,int b,int sign)
{
    if (b<l || a>r) return;
    if (a<=l && r<=b) {
        tree[j].local+=sign;
        tree[j].least+=sign;
        CHECK(tree[j].local>=0);
        return;
    }
    int mid=(l+r)/2;
    range_add(tree,2*j,l,mid,a,b,sign);
    range_add(tree,2*j+1,mid+1,r,a,b,sign);
    tree[j].least=tree[j].local+min(tree[2*j].least,tree[2*j+1].least);
}

static void exclude(Index *p,int i,int hi,int sign)
{
    int radius=p->level-hi;
    if (radius>0) range_add(p->nodes,1,0,(int)p->n-1,i-radius+1,i+radius-1,sign);
}

static Index build(const Sample *s,unsigned n,int level)
{
    CHECK(n && !(n&(n-1)) && n<=65536);
    Index p={n,level,calloc(2*n,sizeof(Node))};
    CHECK(p.nodes);
    for (unsigned i=0;i<n;i++) {
        set_bounds(&p,i,s[i]);
        exclude(&p,(int)i,s[i].hi,1);
    }
    return p;
}

static void correct(Index *p,unsigned i,Sample old,Sample fresh)
{
    exclude(p,(int)i,old.hi,-1);
    set_bounds(p,i,fresh);
    exclude(p,(int)i,fresh.hi,1);
}

enum { IMPOSSIBLE, AVOID, HIT, BOTH };

static unsigned verdict(const Index *p)
{
    Node root=p->nodes[1];
    if (!root.b.valid) return IMPOSSIBLE;
    return (root.least ? 0:HIT)|(root.b.high_lower<p->level ? AVOID:0);
}

static unsigned status(Summary s)
{
    if (s.lo>s.hi) return IMPOSSIBLE;
    return (s.cut<=s.hi ? HIT:0)|(s.forced ? 0:AVOID);
}

static bool same(Summary a,Summary b)
{
    return a.lo==b.lo && a.hi==b.hi && a.cut==b.cut && a.forced==b.forced;
}

static Summary replay(const Sample *s,unsigned n,int level,Summary *cache,unsigned start)
{
    Summary p=start ? cache[start-1]:initial(s[0].lo,s[0].hi,level);
    if (!start) {
        if (cache) cache[0]=p;
        start=1;
    }
    for (unsigned i=start;i<n;i++) {
        p=extend(p,s[i].lo,s[i].hi,1,level);
        if (!cache) continue;
        if (same(cache[i],p)) return cache[n-1];
        cache[i]=p;
    }
    return p;
}

/* Every one of 2^n fragments has a different vector of answers when
 * tested with n pairs of exact endpoint readings. */
static void distinguish(void)
{
    enum { N=10, LAST=N+1 };
    for (unsigned code=0;code<(1u<<N);code++) {
        Sample s[N+2];
        for (int i=1;i<=N;i++) s[i]=(Sample){-LAST,(code>>(i-1)&1) ? 0:-1};
        unsigned recovered=0;
        for (int j=1;j<=N;j++) {
            s[0]=(Sample){-j,-j};
            s[LAST]=(Sample){j-LAST,j-LAST};
            unsigned value=status(replay(s,N+2,0,NULL,0));
            CHECK(value&AVOID);
            if (value&HIT) recovered|=1u<<(j-1);
        }
        CHECK(recovered==code);
    }
}

static void exhaustive(void)
{
    Sample options[10];
    unsigned count=0;
    for (int x=0;x<4;x++) for (int y=x;y<4;y++) options[count++]=(Sample){x,y};
    unsigned edits=0;
    for (int level=0;level<=4;level++) for (unsigned code=0;code<10000;code++) {
        Sample s[4];
        for (unsigned i=0,k=code;i<4;i++,k/=10) s[i]=options[k%10];
        Index p=build(s,4,level);
        unsigned initial=status(replay(s,4,level,NULL,0));
        CHECK(initial==verdict(&p));
        for (unsigned i=0;i<4;i++) for (unsigned j=0;j<count;j++) {
            Sample old=s[i];
            correct(&p,i,old,options[j]);
            s[i]=options[j];
            CHECK(verdict(&p)==status(replay(s,4,level,NULL,0)));
            correct(&p,i,s[i],old);
            s[i]=old;
            CHECK(verdict(&p)==initial);
            edits++;
        }
        free(p.nodes);
    }
    printf("Interior: 1024 distinguishable fragments, %u corrections and reversals\n",edits);
}

static double now(void)
{
    struct timespec t;
#ifdef CLOCK_MONOTONIC_RAW
    CHECK(!clock_gettime(CLOCK_MONOTONIC_RAW,&t));
#else
    CHECK(!clock_gettime(CLOCK_MONOTONIC,&t));
#endif
    return t.tv_sec+1e-9*t.tv_nsec;
}

enum { FULL, PREFIX, COVER, COUNT, METHODS, TRIALS=7, WARM=64, STEPS=2048 };
static double run(unsigned method,unsigned n,bool prior,unsigned *observed)
{
    Sample *s=malloc(n*sizeof *s);
    Summary *cache=method==PREFIX ? calloc(n,sizeof *cache):NULL;
    CHECK(s && (method!=PREFIX || cache));
    for (unsigned i=0;i<n;i++) s[i]=(Sample){-2,-1};
    if (prior) s[0].hi=0;
    Index index={0};
    if (method==COVER) index=build(s,n,0);
    if (cache) {
        /* No uninitialized entry can compare equal to a valid result. */
        for (unsigned i=0;i<n;i++) cache[i].lo=999;
        replay(s,n,0,cache,0);
    }
    /* Strong control restricted to these workloads. A zero cap leaves
     * its own sample time available. A minus-one cap excludes only
     * that integer time. All lower bounds are minus two. */
    unsigned available=prior;
    double start=0;
    for (unsigned i=0;i<STEPS+WARM;i++) {
        if (i==WARM) start=now();
        unsigned j=1+((i/2)*7919u)%(n-2);
        Sample fresh={-2,i%2 ? -1:0};
        if (method==COVER) correct(&index,j,s[j],fresh);
        if (method==COUNT) {
            available-=s[j].hi==0;
            available+=fresh.hi==0;
        }
        s[j]=fresh;
        if (method==COUNT) observed[i]=available ? BOTH:AVOID;
        else if (method==COVER) observed[i]=verdict(&index);
        else observed[i]=status(replay(s,n,0,cache,cache ? j:0));
    }
    double elapsed=now()-start;
    free(index.nodes);
    free(cache);
    free(s);
    return elapsed*1e9/STEPS;
}

static double median(double *v)
{
    for (unsigned i=1;i<TRIALS;i++) for (unsigned j=i;j && v[j]<v[j-1];j--) {
        double tmp=v[j];
        v[j]=v[j-1];
        v[j-1]=tmp;
    }
    return v[TRIALS/2];
}

void interior(void)
{
    distinguish();
    exhaustive();
    if (!getenv("QUAD_INTERFACE_BENCH")) return;
    for (unsigned n=64;n<=4096;n*=8) for (unsigned prior=0;prior<2;prior++) {
        double samples[METHODS][TRIALS];
        unsigned observed[WARM+STEPS];
        for (unsigned t=0;t<TRIALS;t++) for (unsigned pass=0;pass<METHODS;pass++) {
            unsigned m=(pass+t)%METHODS;
            samples[m][t]=run(m,n,prior,observed);
            for (unsigned j=0;j<WARM+STEPS;j++) CHECK(observed[j]==(prior || !(j%2) ? BOTH:AVOID));
        }
        printf("Interior n=%u prior=%u ns full=%.1f prefix=%.1f coverage=%.1f count=%.1f bytes=%zu/%zu/%zu\n",
               n,prior,median(samples[FULL]),median(samples[PREFIX]),median(samples[COVER]),median(samples[COUNT]),
               n*sizeof(Sample),n*(sizeof(Sample)+sizeof(Summary)),n*(sizeof(Sample)+2*sizeof(Node)));
    }
}
