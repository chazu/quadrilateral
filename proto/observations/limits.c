#include "check.h"
#include "watch.h"
#include <time.h>

/* The same deterministic transition system as views.quad, restricted
 * to the inputs that can affect the published truth. Every action is
 * total. Nine set commands and one model toggle. */
enum { CONFIGS=54, ACTIONS=10 };
static int observe(int s)
{
    int bit = s/27 ? s/3%3 : s%3;
    int gate = s/9%3;
    return !bit || !gate ? 0 : bit==1 && gate==1 ? 1 : 2;
}

static int apply(int s, int a)
{
    if (a==9) return (s+27)%54;
    int radix[] = {1,3,9};
    int r=radix[a/3];
    return s + r*(a%3 - s/r%3);
}

/* Check the abstract machine used for minimization against real
 * commands and the generated plan, including inactive input writes. */
static void compare_state(Stream *stream, unsigned key, int s)
{
    const char *value[]={"false","true","unknown"};
    sample(stream,false);
    CHECK(!strcmp(stream->last.values[key].symbol,value[observe(s)]));
    QWorld *w=stream->world;
    QwPhen source;
    WORLD(qw_find_phenomenon(w,"source",&source));
    CHECK(!strcmp(qw_active_model(w,source),s/27 ? "right" : "left"));
    CHECK(qw_get_set(w,"source.left.bit")==1u+s%3);
    CHECK(qw_get_set(w,"source.right.bit")==1u+s/3%3);
    CHECK(qw_get_set(w,"out.gate")==1u+s/9%3);
}

void check_commands(const Plan *p, const QiOptions *opts, unsigned published)
{
    QWorld *w=NULL;
    WORLD(qi_instantiate(p->ir,1,opts,&w,NULL));
    WORLD(qw_run(w,0));
    Stream stream;
    CHECK(subscribe(&stream,p,w));
    QwPhen source;
    WORLD(qw_find_phenomenon(w,"source",&source));
    const char *path[]={"source.left.bit","source.right.bit","out.gate"};
    for (int s=0; s<CONFIGS; s++) for (int a=0; a<ACTIONS; a++) {
        const char *model=s/27 ? "right" : "left";
        if (strcmp(qw_active_model(w,source),model)) WORLD(qw_switch_to(w,source,model));
        for (int j=0, n=s; j<3; j++, n/=3) WORLD(qw_input_set(w,path[j],1+n%3));
        compare_state(&stream,published,s);
        if (a==9) WORLD(qw_switch_to(w,source,s/27 ? "left" : "right"));
        else WORLD(qw_input_set(w,path[a/3],1+a%3));
        compare_state(&stream,published,apply(s,a));
    }
    printf("Checked %d state-command pairs against the settled world and observation plan\n",CONFIGS*ACTIONS);
    qw_free(w);
}

static bool compatible(int s, int t, const int *classes)
{
    if (classes[s]!=classes[t]) return false;
    for (int a=0; a<ACTIONS; a++)
        if (classes[apply(s,a)]!=classes[apply(t,a)]) return false;
    return true;
}

static void memory_bound(void)
{
    int classes[CONFIGS], count=3, depth=0;
    for (int s=0; s<CONFIGS; s++) classes[s]=observe(s);
    printf("Exact observer classes by future command depth: %d",count);
    for (;;) {
        int next[CONFIGS], n=0;
        for (int s=0; s<CONFIGS; s++) {
            int t=0;
            while (t<s && !compatible(s,t,classes)) t++;
            next[s]=s==t ? n++ : next[t];
        }
        if (n==count) break;
        CHECK(n>count);
        memcpy(classes,next,sizeof next);
        if (!depth) CHECK(n==33);
        count=n;
        depth++;
        printf(" -> %d",count);
    }
    printf(" (stable after %d)\n",depth);
    CHECK(count==54 && depth==2);
    /* Every pair finally split has a finite distinguishing continuation.
     * Immediate witness even when the old gate is part of the edit. */
    CHECK(observe(0)==observe(1) && observe(apply(0,7))!=observe(apply(1,7)));
}

/* Hidden state 0 survives every input. On 1 it can also go to 1.
 * Every positive state moves up by one until k, then expires.
 * State 0 is implicit. The observer asks whether k is possible.
 * Enumerate using the fine transition relation, compare with an
 * independent rolling history implementation. */
static uint32_t successors(uint32_t set, int input, int k)
{
    uint32_t out=input ? 1u : 0;
    for (int s=1; s<k; s++)
        if (set & (1u<<(s-1))) out |= 1u<<s;
    return out;
}

/* Budget h includes the current observation. Compare the zero-filled
 * representative with every actual witness set. Reify separately by
 * replaying the retained suffix of the control log from the h-bit prefix. */
static void refinement(uint32_t (*table)[2], int k)
{
    uint32_t rows=1u<<k, top=rows>>1;
    for (int h=0; h<=k; h++) {
        int missing=k-h;
        uint32_t exact=0, diverge=0;
        for (uint32_t m=0; m<rows; m++) {
            uint32_t prefix=m>>missing, rep=prefix<<missing;
            exact += rep==m;
            uint32_t a=m, b=rep;
            for (int i=0; i<h; i++) {
                CHECK(!((a^b)&top));
                a=table[a][0];
                b=table[b][0];
            }
            diverge += !!((a^b)&top);
            uint32_t restored=prefix;
            for (int i=missing-1; i>=0; i--) restored=table[restored][(m>>i)&1];
            CHECK(restored==m);
        }
        CHECK(exact==(1u<<h) && diverge==(h==k ? 0 : rows/2));
        if (h==k/2)
            printf("Refinement k=%d h=%d: %u/%u exact without log, %u diverge at next answer, %u/%u recovered with %d bits\n",
                   k,h,exact,rows,diverge,rows,rows,missing);
    }
}

static void subset_cost(int k, bool bench)
{
    uint32_t rows=1u<<k, top=rows>>1;
    uint32_t (*table)[2]=malloc(rows*sizeof *table);
    CHECK(table);
    clock_t begin=clock();
    /* For set m>0, m/2 is smaller and reached first. Its m%2 successor
     * proves reachability of m. No queue or visited set is needed. */
    for (uint32_t m=0; m<rows; m++) {
        CHECK(!m || table[m/2][m%2]==m);
        for (int u=0; u<2; u++) {
            table[m][u]=successors(m,u,k);
            CHECK(table[m][u]==((2*m+(unsigned)u)&(rows-1)));
        }
    }
    clock_t built=clock();
    for (uint32_t m=0; m<rows; m++) {
        /* All k future observations under zero reconstruct m. */
        uint32_t image=0, current=m;
        for (int i=0; i<k; i++) {
            image=2*image+!!(current & top);
            current=table[current][0];
        }
        CHECK(image==m);
    }
    if (k==16) refinement(table,k);
    if (bench) {
        /* Same reproducible control stream, excluding construction. */
        const int steps=4000000;
        uint32_t sum[2]={0};
        double seconds[2];
        for (int mode=0; mode<2; mode++) {
            uint32_t m=0, rng=97;
            clock_t start=clock();
            for (int i=0; i<steps; i++) {
                rng=rng*1664525u+1013904223u;
                uint32_t u=rng>>31;
                m=mode ? (2*m+u)&(rows-1) : table[m][u];
                sum[mode] += !!(m & top);
            }
            seconds[mode]=(clock()-start)/(double)CLOCKS_PER_SEC;
        }
        CHECK(sum[0]==sum[1] && sum[0]>0);
        printf("k=%d fine=%d summaries=%u bytes=%zu build_ms=%.2f table_ms=%.2f rolling_ms=%.2f ones=%u\n",
               k,k+1,rows,rows*sizeof *table,1000.0*(built-begin)/CLOCKS_PER_SEC,
               seconds[0]*1000,seconds[1]*1000,sum[0]);
    }
    free(table);
}

void limits(void)
{
    memory_bound();
    bool bench=getenv("QUAD_OBS_BENCH")!=NULL;
    for (int k=1; k<=16; k++) subset_cost(k,bench && k%4==0);
    if (bench) subset_cost(20,true);
    printf("Witness sets verified through k=%d: all reachable and distinguishable\n",bench ? 20 : 16);
}
