#include "lab.h"

/* Continuous paths with a symmetric rate bound on each segment.
 * All fixtures have small integer endpoints, thresholds and budgets.
 * A cut above hi means that no path has hit the threshold. */
typedef struct { int lo, hi, cut; bool forced; } Summary;
typedef struct { unsigned hit, avoid; } Paths;
enum { OFFSET=3, VALUES=4 };
static int min(int a,int b) { return a<b ? a:b; }
static int max(int a,int b) { return a>b ? a:b; }

static Summary initial(int lo,int hi,int level)
{
    return (Summary){lo,hi,min(hi+1,max(lo,level)),lo>=level};
}

static Summary extend(Summary a,int lo,int hi,int c,int level)
{
    CHECK(c>=0);
    if (a.lo>a.hi) return a;
    int l=max(lo,a.lo-c), h=min(hi,a.hi+c);
    if (l>h) return (Summary){.lo=1,.hi=0};
    /* A hit before the segment survives if its least feasible endpoint
     * can reach the new value. A hit inside needs time to rise and fall. */
    int cut=max(level,2*level-a.hi)-c;
    if (a.cut<=a.hi) cut=min(cut,a.cut-c);
    return (Summary){l,h,min(h+1,max(l,cut)),a.forced || l>=level};
}

static unsigned range(int lo,int hi)
{
    unsigned mask=0;
    for (int i=lo;i<=hi;i++) mask|=1u<<(i+OFFSET);
    return mask;
}

static Paths possibilities(Summary s,int level)
{
    if (s.lo>s.hi) return (Paths){0};
    return (Paths){range(s.cut,s.hi),s.forced ? 0:range(s.lo,min(level-1,s.hi))};
}

/* The independent finite oracle spends one unit of movement at a time.
 * It remembers both alternatives when the same value is reachable by
 * paths with and without a hit. Interior positions can exceed the samples. */
static Paths walk(Paths p,int c,int level,bool endpoints)
{
    unsigned below=(1u<<(level+OFFSET))-1;
    for (int t=0;t<c;t++) {
        p.hit|=(p.hit<<1)|(p.hit>>1);
        p.avoid|=(p.avoid<<1)|(p.avoid>>1);
        if (!endpoints || t+1==c) {
            p.hit|=p.avoid&~below;
            p.avoid&=below;
        }
    }
    return p;
}

static Paths sample_at(Paths p,int lo,int hi)
{
    unsigned mask=range(lo,hi);
    return (Paths){p.hit&mask,p.avoid&mask};
}

static bool same(Paths a,Paths b) { return a.hit==b.hit && a.avoid==b.avoid; }

static void ground(bool hit)
{
    Front *f=load_source("proto/interfaces/trajectory.quad",hit ? "segment: #Hit":"segment: #Avoid");
    QIr *ir=qf_elaborate(f,NULL);
    if (!ir) diagnostics(f);
    CHECK(ir);
    QWorld *w;
    WORLD(qi_instantiate(ir,0,NULL,&w,NULL));
    const char *names[]={"segment.x","segment.y","segment.c","segment.level"};
    QnCell cells[4];
    for (unsigned i=0;i<4;i++) WORLD(qw_find(w,names[i],&cells[i]));
    QNet *net=qw_net(w);
    for (int x=0;x<VALUES;x++) for (int y=0;y<VALUES;y++)
        for (int c=-1;c<=3;c++) for (int level=0;level<=VALUES;level++) {
            int v[]={x,y,c,level};
            for (unsigned i=0;i<4;i++) CHECK(qn_stage(net,cells[i],qi_point(v[i]))==QN_OK);
            CHECK(qn_begin_epoch(net)==QN_OK);
            QnStatus s=qn_propagate(net);
            CHECK(s==QN_OK || s==QN_CONTRADICTION);
            Paths p={0};
            if (x>=level) p.hit=range(x,x);
            else p.avoid=range(x,x);
            Paths q=sample_at(walk(p,c,level,false),y,y);
            CHECK((s==QN_OK)==(c>=0 && (hit ? q.hit:q.avoid)));
        }
    qw_free(w);
    qi_free(ir);
    qf_free(f);
}

typedef struct { unsigned invalid, never, maybe, forced, missed, different; } Counts;

static void sweep(Summary s,Paths p,Paths endpoints,int level,int remaining,Counts *counts)
{
    Paths result=possibilities(s,level);
    CHECK(same(p,result));
    CHECK(!(endpoints.hit&~p.hit) && !(p.avoid&~endpoints.avoid));
    if (!remaining) {
        if (!p.hit && !p.avoid) counts->invalid++;
        else if (!p.hit) counts->never++;
        else if (!p.avoid) counts->forced++;
        else counts->maybe++;
        counts->missed+=p.hit && !endpoints.hit;
        counts->different+=!same(p,endpoints);
        return;
    }
    for (int c=0;c<=3;c++) {
        Paths advanced=walk(p,c,level,false), sparse=walk(endpoints,c,level,true);
        for (int lo=0;lo<VALUES;lo++) for (int hi=lo;hi<VALUES;hi++)
            sweep(extend(s,lo,hi,c,level),sample_at(advanced,lo,hi),
                  sample_at(sparse,lo,hi),level,remaining-1,counts);
    }
}

void trajectory(void)
{
    ground(true);
    ground(false);
    Counts c={0};
    for (int level=0;level<=VALUES;level++)
        for (int lo=0;lo<VALUES;lo++) for (int hi=lo;hi<VALUES;hi++) {
            Paths p={range(max(level,lo),hi),range(lo,min(level-1,hi))};
            sweep(initial(lo,hi,level),p,p,level,3,&c);
        }
    /* Identical current range and event verdict. A new observation
     * selects different answers because the old cuts differed. */
    Summary a=extend(initial(0,0,2),0,1,3,2);
    Summary b=extend(initial(1,1,2),0,1,3,2);
    CHECK(a.lo==b.lo && a.hi==b.hi && !a.forced && !b.forced && a.cut==1 && b.cut==0);
    a=extend(a,0,0,0,2);
    b=extend(b,0,0,0,2);
    CHECK(!possibilities(a,2).hit && possibilities(b,2).hit);
    CHECK(c.invalid+c.never+c.maybe+c.forced==3200000 && c.missed && c.different>c.missed);
    printf("Trajectories: invalid=%u never=%u maybe=%u forced=%u endpoint misses=%u "
           "different alternatives=%u\n",c.invalid,c.never,c.maybe,c.forced,c.missed,c.different);
}
