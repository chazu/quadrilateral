#include "history.h"
#include <time.h>
#include <limits.h>

/* One bit per possible state. A block summarizes the relation between
 * its two ends, without picking one hidden path through the block. */
typedef uint8_t Set;
typedef struct { Set row[STATES]; } Block;
typedef struct {
    Block leaf[9];
    Set image[9][256], answers[256];
} Tables;

static Tables tables(const Catalog *entries,const Law *l)
{
    Tables t={0};
    for (unsigned k=0;k<9;k++) {
        for (unsigned x=0;x<STATES;x++) for (unsigned u=0;u<2;u++)
            for (unsigned y=0;y<STATES;y++)
                if ((l->post[x][u]&(1u<<y)) &&
                    (entries->allowed[k]&(1u<<(2*u+l->reading[y]))))
                    t.leaf[k].row[x]|=1u<<y;
        for (unsigned s=0;s<256;s++) for (unsigned x=0;x<STATES;x++)
            if (s&(1u<<x)) t.image[k][s]|=t.leaf[k].row[x];
    }
    for (unsigned s=0;s<256;s++) for (unsigned x=0;x<STATES;x++)
        if (s&(1u<<x)) t.answers[s]|=1u<<l->answer[x];
    return t;
}

static Set apply(const Block *b,Set s)
{
    Set post=0;
    for (unsigned i=0;i<STATES;i++) if (s&(1u<<i)) post|=b->row[i];
    return post;
}

static Block compose(const Block *a,const Block *b)
{
    Block result;
    for (unsigned i=0;i<STATES;i++) result.row[i]=apply(b,a->row[i]);
    return result;
}

static bool singleton(unsigned s) { return s && !(s&(s-1)); }

static unsigned index_of(Set s)
{
    CHECK(singleton(s));
    unsigned x=0;
    while (!(s&(1u<<x))) x++;
    return x;
}

/* Recognize a deterministic affine Boolean update from its entire table.
 * For a flipped command, propagate its difference through later steps. */
static bool responses(const Law *l,Set *effect,unsigned n)
{
    unsigned y[STATES][2];
    for (unsigned x=0;x<STATES;x++) for (unsigned u=0;u<2;u++) {
        if (!singleton(l->post[x][u])) return false;
        y[x][u]=index_of(l->post[x][u]);
    }
    unsigned base=y[0][0], change=y[0][1]^base;
    for (unsigned x=0;x<STATES;x++) for (unsigned u=0;u<2;u++) {
        unsigned value=base^(u ? change:0);
        for (unsigned b=1;b<STATES;b*=2) if (x&b) value^=y[b][0]^base;
        if (value!=y[x][u]) return false;
    }
    for (unsigned i=n;i>0;i--) {
        effect[i-1]=change;
        change=y[change][0]^base;
    }
    return true;
}

enum { REPLAY, PREFIX, TREE, AFFINE, METHODS };
typedef struct {
    unsigned revision, n, method;
    Set initial, final;
    uint8_t *log;
    Set *cache;
    Block *tree;
} Reader;

static Set replay(const Tables *t,Reader *r)
{
    Set s=r->initial;
    for (unsigned i=0;i<r->n;i++) {
        s=t->image[r->log[i]][s];
        if (r->method==PREFIX) r->cache[i]=s;
    }
    return s;
}

static Reader start(const Tables *t,const Law *l,unsigned method,
                    const uint8_t *log,unsigned n,Set initial)
{
    CHECK(n>=2 && !(n&(n-1)));
    Reader r={.n=n,.method=method,.initial=initial};
    r.log=malloc(n);
    CHECK(r.log);
    memcpy(r.log,log,n);
    if (method==TREE) {
        r.tree=calloc(2*n,sizeof(Block));
        CHECK(r.tree);
        for (unsigned i=0;i<n;i++) r.tree[n+i]=t->leaf[log[i]];
        for (unsigned i=n-1;i;i--) r.tree[i]=compose(&r.tree[2*i],&r.tree[2*i+1]);
        r.final=apply(&r.tree[1],initial);
    } else {
        if (method!=REPLAY) {
            r.cache=malloc(n);
            CHECK(r.cache);
        }
        r.final=replay(t,&r);
        if (method==AFFINE) {
            CHECK(responses(l,r.cache,n) && singleton(r.final));
            for (unsigned i=1;i<n;i++) CHECK(log[i]==1 || log[i]==2);
        }
    }
    return r;
}

static void finish(Reader *r)
{
    free(r->tree);
    free(r->cache);
    free(r->log);
}

typedef struct { unsigned revision, at, before, after; } Edit;
typedef struct { Set remove, add, possible; } Delta;

static Set publish(Set answers) { return singleton(answers) ? answers:0; }

/* Replacing a dated fact is one revision. Publish only the consolidated
 * difference between exact answers, even when the result becomes empty. */
static bool replace(const Tables *t,Reader *r,Edit edit,Delta *delta)
{
    unsigned i=edit.at;
    if (r->revision==UINT_MAX || edit.revision!=r->revision+1 || i>=r->n ||
        edit.before!=r->log[i] || edit.after>=9) return false;
    if (r->method==AFFINE && (!i || edit.before+edit.after!=3 ||
        edit.after<1 || edit.after>2)) return false;
    Set old=publish(t->answers[r->final]);
    r->log[i]=edit.after;
    r->revision++;
    switch (r->method) {
    case REPLAY:
        r->final=replay(t,r);
        break;
    case PREFIX: {
        Set s=i ? r->cache[i-1]:r->initial;
        for (;i<r->n;i++) {
            s=t->image[r->log[i]][s];
            if (r->cache[i]==s) break;
            r->cache[i]=s;
        }
        r->final=r->cache[r->n-1];
        break;
    }
    case TREE:
        i+=r->n;
        r->tree[i]=t->leaf[edit.after];
        while ((i/=2)) {
            Block b=compose(&r->tree[2*i],&r->tree[2*i+1]);
            if (!memcmp(&b,&r->tree[i],sizeof b)) break;
            r->tree[i]=b;
        }
        r->final=apply(&r->tree[1],r->initial);
        break;
    case AFFINE:
        r->final=1u<<(index_of(r->final)^r->cache[i]);
        break;
    default: CHECK(0);
    }
    Set possible=t->answers[r->final], fresh=publish(possible);
    *delta=(Delta){old&~fresh,fresh&~old,possible};
    return true;
}

/* Decode the ternary digits independently. Visit each compatible path
 * without the compiled match masks, block products or lookup tables. */
static Set enumerate(const Law *l,unsigned code,unsigned n,unsigned x)
{
    if (!n) return 1u<<l->answer[x];
    unsigned command=code%3, reading=(code/3)%3;
    Set result=0;
    for (unsigned u=0;u<2;u++) if (!command || command==u+1)
        for (unsigned y=0;y<STATES;y++)
            if ((l->post[x][u]&(1u<<y)) && (!reading || reading==l->reading[y]+1))
                result|=enumerate(l,code/9,n-1,y);
    return result;
}

static void verify(const Catalog *entries,const Law *l,unsigned *counts,
                   const char *name,unsigned states,unsigned command_states)
{
    enum { N=4, LOGS=9*9*9*9 };
    Tables t=tables(entries,l);
    Set oracle[LOGS]={0};
    for (unsigned code=0;code<LOGS;code++)
        for (unsigned x=0;x<STATES;x++) oracle[code]|=enumerate(l,code,N,x);
    storage(l,name,oracle,N,states,command_states);
    for (unsigned code=0;code<LOGS;code++) {
        uint8_t log[N];
        for (unsigned i=0,v=code;i<N;i++,v/=9) log[i]=v%9;
        Reader r[3];
        for (unsigned m=0;m<3;m++) {
            r[m]=start(&t,l,m,log,N,255);
            CHECK(t.answers[r[m].final]==oracle[code]);
        }
        for (unsigned i=0,stride=1;i<N;i++,stride*=9)
            for (unsigned k=0;k<9;k++) if (k!=log[i]) {
                Set from=oracle[code], to=oracle[code-log[i]*stride+k*stride];
                counts[!to ? 0:singleton(to) ? 1:2]++;
                for (unsigned m=0;m<3;m++) {
                    Delta d;
                    Edit e={r[m].revision+1,i,log[i],k};
                    CHECK(!replace(&t,&r[m],(Edit){e.revision,i,k,log[i]},&d));
                    CHECK(replace(&t,&r[m],e,&d) && d.possible==to);
                    CHECK(d.remove==(publish(from)&~publish(to)));
                    CHECK(d.add==(publish(to)&~publish(from)));
                    CHECK(!replace(&t,&r[m],e,&d));
                    CHECK(replace(&t,&r[m],(Edit){e.revision+1,i,k,log[i]},&d));
                    CHECK(d.possible==from && d.remove==(publish(to)&~publish(from)));
                    CHECK(d.add==(publish(from)&~publish(to)));
                }
            }
        for (unsigned m=0;m<3;m++) finish(&r[m]);
    }
}

static void measure(const Catalog *,const Law *,const char *,unsigned,bool);

void revisions(const Catalog *entries,const Law *shift,const Law *toggle,
               const Law *coupled,const Law *branch,const Law *part,bool bench)
{
    /* Equal endpoint sets from an unrestricted prior need not make two
     * fragments interchangeable. The last command sets c to zero in both. */
    Tables t=tables(entries,toggle);
    Block zero=compose(&t.leaf[1],&t.leaf[1]);
    Block one=compose(&t.leaf[2],&t.leaf[1]);
    CHECK(apply(&zero,255)==apply(&one,255));
    CHECK(apply(&zero,1)!=apply(&one,1));
    unsigned counts[3]={0};
    const Law *laws[]={shift,toggle,coupled,branch,part};
    const char *names[]={"shift","toggle","coupled","branch","twoBits"};
    const unsigned states[]={729,2187,243,81,81}, command_states[]={8,16,0,0,0};
    for (unsigned i=0;i<5;i++)
        verify(entries,laws[i],counts,names[i],states[i],command_states[i]);
    CHECK(counts[0] && counts[1] && counts[2]);
    printf("Corrections: inconsistent=%u exact=%u ambiguous=%u\n",counts[0],counts[1],counts[2]);
    Set scratch[4];
    CHECK(!responses(coupled,scratch,4) && !responses(branch,scratch,4));
    for (unsigned n=16;n<=4096;n*=16) {
        measure(entries,shift,"shift",n,bench);
        measure(entries,toggle,"toggle",n,bench);
    }
}

static double now(void)
{
    struct timespec ts;
    CHECK(!clock_gettime(CLOCK_MONOTONIC,&ts));
    return ts.tv_sec+ts.tv_nsec*1e-9;
}

static unsigned draw(uint32_t *seed)
{
    *seed=*seed*1664525u+1013904223u;
    return *seed;
}

enum { TRIALS=7, WARM=128, EDITS=4096 };

static double median(double *a)
{
    for (unsigned i=1;i<TRIALS;i++) for (unsigned j=i;j && a[j]<a[j-1];j--) {
        double tmp=a[j];
        a[j]=a[j-1];
        a[j-1]=tmp;
    }
    return a[TRIALS/2];
}

static void measure(const Catalog *entries,const Law *l,const char *name,unsigned n,bool bench)
{
    Tables t=tables(entries,l);
    uint32_t seed=4189;
    uint8_t log[4096], current[4096];
    Edit changes[WARM+EDITS];
    CHECK(n<=sizeof log);
    /* Anchor a0=a1=0 and u1=0. Every later entry is a known command.
     * Only these later commands may flip. */
    log[0]=4;
    for (unsigned i=1;i<n;i++) log[i]=1+(draw(&seed)>>31);
    memcpy(current,log,n);
    for (unsigned j=0;j<WARM+EDITS;j++) {
        unsigned i=1+draw(&seed)%(n-1);
        changes[j]=(Edit){j+1,i,current[i],3u-current[i]};
        current[i]=changes[j].after;
    }
    Set initial=0;
    for (unsigned x=0;x<STATES;x++) if (!l->reading[x]) initial|=1u<<x;
    Reader readers[METHODS];
    for (unsigned m=0;m<METHODS;m++) readers[m]=start(&t,l,m,log,n,initial);
    Delta rejected;
    Reader *fast=&readers[AFFINE];
    CHECK(!replace(&t,fast,(Edit){1,0,log[0],0},&rejected));
    CHECK(!replace(&t,fast,(Edit){1,1,log[1],0},&rejected));
    CHECK(!replace(&t,fast,(Edit){2,1,log[1],3u-log[1]},&rejected));
    CHECK(!fast->revision && !memcmp(fast->log,log,n));
    unsigned changed=0;
    for (unsigned j=0;j<WARM+EDITS;j++) {
        Delta expected={0};
        for (unsigned m=0;m<METHODS;m++) {
            Delta d;
            CHECK(replace(&t,&readers[m],changes[j],&d));
            CHECK(singleton(d.possible));
            if (!m) expected=d;
            CHECK(d.possible==expected.possible && d.remove==expected.remove && d.add==expected.add);
        }
        changed+=j>=WARM && expected.add;
    }
    for (unsigned m=0;m<METHODS;m++) finish(&readers[m]);
    if (!bench) return;
    double times[METHODS][TRIALS];
    uint64_t reference=0;
    for (unsigned trial=0;trial<TRIALS;trial++) for (unsigned pass=0;pass<METHODS;pass++) {
        unsigned m=(trial+pass)%METHODS;
        Reader r=start(&t,l,m,log,n,initial);
        Delta d;
        for (unsigned j=0;j<WARM;j++) CHECK(replace(&t,&r,changes[j],&d));
        uint64_t digest=0;
        double begin=now();
        for (unsigned j=WARM;j<WARM+EDITS;j++) {
            CHECK(replace(&t,&r,changes[j],&d));
            digest=digest*31+d.possible+256u*d.remove+65536u*d.add;
        }
        times[m][trial]=(now()-begin)*1e9/EDITS;
        if (!trial && !pass) reference=digest;
        CHECK(digest==reference);
        finish(&r);
    }
    printf("History %s n=%u changed=%u/%d ns/edit replay=%.2f prefix=%.2f tree=%.2f affine=%.2f\n",
           name,n,changed,EDITS,median(times[REPLAY]),median(times[PREFIX]),
           median(times[TREE]),median(times[AFFINE]));
}
