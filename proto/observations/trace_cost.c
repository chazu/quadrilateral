#include "check.h"
#include <time.h>

/* A passive replica receives a packed change mask for a Boolean
 * observation and a packed one-bit command per lane. The hidden state
 * is a 32-bit cyclic register. For a common command its step is bijective. */
enum { LANES=16384, GROUPS=LANES/64, TICKS=192, TRIALS=7 };
typedef struct {
    uint64_t drive[GROUPS], change[GROUPS];
    unsigned revision;
} Frame;
typedef struct {
    uint64_t plane[32][GROUPS];
    unsigned revision, depth;
} History;

static uint32_t random_word(uint32_t *s)
{
    *s^=*s<<13;
    *s^=*s>>17;
    *s^=*s<<5;
    return *s;
}

static void snapshot(History *h,const uint32_t *x,unsigned t)
{
    memset(h,0,sizeof *h);
    h->revision=t;
    for (unsigned i=0;i<LANES;i++)
        h->plane[t%32][i/64]|=(uint64_t)(x[i]>>31)<<(i%64);
}

/* Replace the old high bit with the incoming low bit. A plane lives
 * through thirty further shifts. The latest plane holds the new high bit. */
static bool consume(History *h,const Frame *f)
{
    if (f->revision!=h->revision+1) return false;
    uint64_t *old=h->plane[h->revision%32], *current=h->plane[f->revision%32];
    for (unsigned j=0;j<GROUPS;j++) {
        current[j]=old[j]^f->change[j];
        old[j]^=f->drive[j];
    }
    h->revision++;
    if (h->depth<31) h->depth++;
    return true;
}

static bool refine(const History *h,unsigned i,uint32_t *out)
{
    if (h->depth<31 || i>=LANES) return false;
    uint32_t x=0;
    for (unsigned j=0;j<32;j++)
        x|=(uint32_t)((h->plane[(h->revision-1-j)%32][i/64]>>(i%64))&1)<<j;
    *out=x;
    return true;
}

/* Same plane layout with the full initial state. The old high plane
 * becomes the new low plane. The other 31 planes rotate by indexing. */
static void transpose(History *h,const uint32_t *x)
{
    memset(h,0,sizeof *h);
    h->depth=31;
    for (unsigned i=0;i<LANES;i++) for (unsigned b=0;b<32;b++)
        h->plane[31-b][i/64]|=(uint64_t)((x[i]>>b)&1)<<(i%64);
}

static void rotate(History *h,const Frame *f)
{
    CHECK(f->revision==h->revision+1);
    for (unsigned i=0;i<GROUPS;i++) h->plane[h->revision%32][i]^=f->drive[i];
    h->revision++;
}

static void step(uint32_t *x,const Frame *f)
{
    for (unsigned i=0;i<LANES;i++)
        x[i]=(x[i]<<1)^((x[i]>>31)^((f->drive[i/64]>>(i%64))&1));
}

/* The producer writes differences by comparing independent snapshots.
 * Check every result after warmup, then lose a frame and resynchronize. */
static void generate(Frame *frames,uint32_t *initial)
{
    uint32_t x[LANES], seed=397;
    for (unsigned i=0;i<LANES;i++) initial[i]=x[i]=random_word(&seed);
    History h, full;
    transpose(&full,x);
    snapshot(&h,x,0);
    for (unsigned t=1;t<=TICKS;t++) {
        Frame *f=&frames[t-1];
        f->revision=t;
        for (unsigned j=0;j<GROUPS;j++) {
            uint64_t lo=random_word(&seed), hi=random_word(&seed);
            f->drive[j]=(hi<<32)|lo;
        }
        for (unsigned i=0;i<LANES;i++) {
            uint32_t old=x[i];
            uint32_t u=(f->drive[i/64]>>(i%64))&1;
            x[i]=2u*old+(old>=0x80000000u ? 1u-u:u);
            f->change[i/64]|=(uint64_t)((old^x[i])>>31)<<(i%64);
        }
        rotate(&full,f);
        for (unsigned i=0;i<LANES;i++) {
            uint32_t value;
            CHECK(refine(&full,i,&value) && value==x[i]);
        }
        if (t==80) continue;
        if (t==81) {
            CHECK(!consume(&h,f) && h.revision==79);
            snapshot(&h,x,t);
        } else {
            CHECK(consume(&h,f));
            CHECK(!consume(&h,f));
        }
        for (unsigned i=0;i<LANES;i++) {
            uint32_t word=0;
            bool ok=refine(&h,i,&word);
            CHECK(ok==(t>=31 && (t<80 || t>=112)));
            if (ok) CHECK(word==x[i]);
        }
    }
}

static double now(void)
{
    struct timespec t;
    CHECK(clock_gettime(CLOCK_MONOTONIC,&t)==0);
    return t.tv_sec+1e-9*t.tv_nsec;
}

enum { WORD, TRACE, PLANES, METHODS };

static double run(const Frame *frames,const uint32_t *initial,int method,
                  unsigned requested,uint64_t *digest)
{
    uint32_t x[LANES];
    History h;
    if (method==TRACE) snapshot(&h,initial,0);
    else if (method==PLANES) transpose(&h,initial);
    else memcpy(x,initial,sizeof x);
    uint64_t sum=0;
    double start=0;
    for (unsigned t=0;t<TICKS;t++) {
        if (t==32) start=now();
        if (method==TRACE) CHECK(consume(&h,&frames[t]));
        else if (method==PLANES) rotate(&h,&frames[t]);
        else step(x,&frames[t]);
        if (t<32) continue;
        for (unsigned j=0;j<requested;j++) {
            unsigned i=(t*137+j*7919)%LANES;
            uint32_t word;
            if (method!=WORD) CHECK(refine(&h,i,&word));
            else word=x[i];
            sum+=word*(uint64_t)(j+1);
        }
    }
    double elapsed=now()-start;
    *digest=sum;
    return elapsed*1e6/(TICKS-32);
}

static double median(double *v)
{
    for (int i=1;i<TRIALS;i++) for (int j=i;j>0 && v[j]<v[j-1];j--) {
        double tmp=v[j-1];
        v[j-1]=v[j];
        v[j]=tmp;
    }
    return v[TRIALS/2];
}

void trace_cost(bool bench)
{
    Frame *frames=calloc(TICKS,sizeof *frames);
    uint32_t initial[LANES];
    CHECK(frames);
    generate(frames,initial);
    uint64_t a,b;
    run(frames,initial,WORD,LANES,&a);
    run(frames,initial,TRACE,LANES,&b);
    CHECK(a==b);
    printf("Trace: %d lanes, %zu fine bytes, %zu plane bytes, 31 commands to refine, gap refused and repaired\n",
           LANES,sizeof initial,sizeof ((History *)0)->plane);
    if (bench) {
        const unsigned loads[]={1,16,64,128,256,512,1024,4096,LANES};
        for (unsigned k=0;k<sizeof loads/sizeof *loads;k++) {
            double samples[METHODS][TRIALS];
            for (unsigned j=0;j<TRIALS;j++) {
                uint64_t digest[METHODS];
                for (unsigned pass=0;pass<METHODS;pass++) {
                    int m=(j+pass)%METHODS;
                    samples[m][j]=run(frames,initial,m,loads[k],&digest[m]);
                }
                CHECK(digest[WORD]==digest[TRACE] && digest[WORD]==digest[PLANES]);
            }
            printf("Requests=%u full_us=%.3f trace_us=%.3f planes_us=%.3f\n",loads[k],
                   median(samples[WORD]),median(samples[TRACE]),median(samples[PLANES]));
        }
    }
    free(frames);
}
