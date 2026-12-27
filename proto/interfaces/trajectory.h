#ifndef QUAD_TRAJECTORY_H
#define QUAD_TRAJECTORY_H
#include "lab.h"

typedef struct { int lo, hi, cut; bool forced; } Summary;
static inline int min(int a,int b) { return a<b ? a:b; }
static inline int max(int a,int b) { return a>b ? a:b; }

static inline Summary initial(int lo,int hi,int level)
{
    return (Summary){lo,hi,min(hi+1,max(lo,level)),lo>=level};
}

static inline Summary extend(Summary a,int lo,int hi,int c,int level)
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

void interior(void);
#endif
