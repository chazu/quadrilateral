#include "history.h"

/* A sealed prefix determines a set of witnesses. The answer has one
 * symbol for inconsistency, one for ambiguity and one per exact value. */
enum { SETS=1<<STATES, LETTERS=9, EDITABLE=3, WAIT=4, LEVELS=EDITABLE+WAIT+1 };
typedef struct {
    unsigned n, alphabet;
    unsigned next[SETS][LETTERS], answer[SETS];
} Observer;

static Observer observer(const Law *l,const Catalog *e,unsigned seed,bool commands)
{
    Observer a={.n=1,.alphabet=commands ? 2:LETTERS};
    unsigned set[SETS]={seed};
    for (unsigned i=0;i<a.n;i++) {
        unsigned values=0;
        for (unsigned x=0;x<l->n;x++) if (set[i]&(1u<<x)) values|=1u<<l->answer[x];
        a.answer[i]=(values&(values-1)) ? SETS:values;
        for (unsigned b=0;b<a.alphabet;b++) {
            unsigned mask=e->allowed[commands ? b+1:b], post=0;
            for (unsigned x=0;x<l->n;x++) if (set[i]&(1u<<x))
                for (unsigned u=0;u<2;u++) for (unsigned y=0;y<l->n;y++)
                    if ((l->post[x][u]&(1u<<y)) && (mask&(1u<<(2*u+l->reading[y]))))
                        post|=1u<<y;
            unsigned j=0;
            while (j<a.n && set[j]!=post) j++;
            if (j==a.n) {
                CHECK(j<SETS);
                set[a.n++]=post;
            }
            a.next[i][b]=j;
        }
    }
    return a;
}

typedef struct { unsigned rep[SETS]; } Classes;

static bool same_after(const Observer *a,unsigned p,unsigned q,const Classes *c)
{
    for (unsigned b=0;b<a->alphabet;b++)
        if (c->rep[a->next[p][b]]!=c->rep[a->next[q][b]]) return false;
    return true;
}

/* Level j compares every continuation of length at least j. At zero
 * refine by the answer and successors. At positive levels omit the
 * immediate answer and compare successors one level earlier. */
static Classes group(const Observer *a,const Classes *c,bool now)
{
    Classes r={0};
    for (unsigned p=0;p<a->n;p++) {
        unsigned q=0;
        while (q<p && ((now && a->answer[p]!=a->answer[q]) || !same_after(a,p,q,c))) q++;
        r.rep[p]=q;
    }
    return r;
}

static bool equal_letters(const Observer *a,const bool *possible,
                          const Classes *rest,unsigned b,unsigned c)
{
    for (unsigned p=0;p<a->n;p++) if (possible[p] &&
        rest->rep[a->next[p][b]]!=rest->rep[a->next[p][c]]) return false;
    return true;
}

typedef struct {
    unsigned prefixes, count;
    unsigned offset[SETS], radix[SETS][EDITABLE], digit[SETS][EDITABLE][LETTERS];
} Code;

/* No suffix enumeration. Compare two letters on every state reachable
 * before their slot, allowing every context after it. */
static Code derive(const Observer *a,const Classes *level,unsigned k,unsigned wait)
{
    Code code={0};
    for (unsigned p=0;p<a->n;p++) if (level[k+wait].rep[p]==p) {
        code.prefixes++;
        code.offset[p]=code.count;
        bool possible[SETS]={0};
        possible[p]=true;
        unsigned ways=1;
        for (unsigned i=0;i<k;i++) {
            const Classes *rest=&level[wait+k-1-i];
            for (unsigned b=0;b<a->alphabet;b++) {
                unsigned c=0;
                while (c<b && !equal_letters(a,possible,rest,b,c)) c++;
                code.digit[p][i][b]=c<b ? code.digit[p][i][c]:code.radix[p][i]++;
            }
            ways*=code.radix[p][i];
            bool next[SETS]={0};
            for (unsigned q=0;q<a->n;q++) if (possible[q])
                for (unsigned b=0;b<a->alphabet;b++) next[a->next[q][b]]=true;
            memcpy(possible,next,sizeof next);
        }
        code.count+=ways;
    }
    return code;
}

/* Independent oracle. Build the entire machine of a prefix and a raw
 * editable buffer. A write does not consume a tick of the restart delay. */
enum { ACTIONS=(1+EDITABLE)*LETTERS };
typedef struct { unsigned to[ACTIONS], output; } Node;
typedef struct { unsigned key[1+ACTIONS], id; } Signature;

static int compare(const void *a,const void *b)
{
    const Signature *x=a,*y=b;
    return memcmp(x->key,y->key,sizeof x->key);
}

static unsigned partition(const Node *machine,unsigned n,unsigned alphabet,
                          unsigned actions,const unsigned *later,unsigned *color)
{
    Signature *s=calloc(n,sizeof *s);
    CHECK(s);
    for (unsigned j=0;j<n;j++) color[j]=later ? 0:machine[j].output;
    unsigned old=0;
    for (;;) {
        for (unsigned j=0;j<n;j++) {
            s[j].id=j;
            s[j].key[0]=color[j];
            for (unsigned z=0;z<actions;z++) {
                const unsigned *table=later && z<alphabet ? later:color;
                s[j].key[1+z]=table[machine[j].to[z]];
            }
        }
        qsort(s,n,sizeof *s,compare);
        unsigned count=0;
        for (unsigned j=0;j<n;j++) {
            if (j && compare(&s[j-1],&s[j])) count++;
            color[s[j].id]=count;
        }
        count++;
        if (count==old) break;
        CHECK(count>old);
        old=count;
    }
    free(s);
    return old;
}

static Node *expand(const Observer *a,unsigned k,unsigned words)
{
    Node *machine=calloc(a->n*words,sizeof *machine);
    CHECK(machine);
    unsigned r=a->alphabet;
    for (unsigned p=0;p<a->n;p++) for (unsigned w=0;w<words;w++) {
        Node *s=&machine[p*words+w];
        unsigned q=p,stride=words;
        for (unsigned i=0;i<k;i++) {
            stride/=r;
            unsigned x=w/stride%r;
            q=a->next[q][x];
            for (unsigned b=0;b<r;b++)
                s->to[(i+1)*r+b]=p*words+w-x*stride+b*stride;
        }
        s->output=a->answer[q];
        for (unsigned b=0;b<r;b++)
            s->to[b]=k ? a->next[p][w/(words/r)]*words+(w*r+b)%words:a->next[p][b];
    }
    return machine;
}

static void verify(const Observer *a,const Classes *levels,unsigned k,
                   const char *name,unsigned *checks)
{
    unsigned words=1;
    for (unsigned i=0;i<k;i++) words*=a->alphabet;
    unsigned n=words*a->n;
    Node *s=expand(a,k,words);
    unsigned *prior=NULL;
    if (name) printf("Restart %s k=%u, checkpoint/total",name,k);
    for (unsigned d=0;d<=WAIT;d++) {
        Code code=derive(a,levels,k,d);
        unsigned *color=malloc(n*sizeof *color), *seen=calloc(n,sizeof *seen);
        CHECK(color && seen);
        CHECK(partition(s,n,a->alphabet,(1+k)*a->alphabet,prior,color)==code.count);
        if (name) printf(" %u/%u",code.prefixes,code.count);
        /* Check the partition, including which histories it merges. */
        for (unsigned j=0;j<n;j++) {
            unsigned p=levels[k+d].rep[j/words], index=0, stride=words;
            for (unsigned i=0;i<k;i++) {
                stride/=a->alphabet;
                unsigned b=(j/stride)%a->alphabet;
                index=index*code.radix[p][i]+code.digit[p][i][b];
            }
            index+=code.offset[p];
            CHECK(index<code.count);
            if (seen[index]) CHECK(seen[index]==color[j]+1);
            seen[index]=color[j]+1;
        }
        for (unsigned j=0;j<code.count;j++) CHECK(seen[j]);
        free(seen);
        free(prior);
        prior=color;
        *checks+=n;
    }
    if (name) putchar('\n');
    free(prior);
    free(s);
}

/* A slot can matter arbitrarily far from the end exactly when two
 * choices lead to different limiting classes. Determine which states
 * occur arbitrarily far from the beginning as well. */
static bool linear(const Observer *a,Classes c)
{
    bool live[SETS]={0};
    for (unsigned i=0;i<a->n;i++) live[i]=true;
    for (;;) {
        Classes next=group(a,&c,false);
        if (!memcmp(&c,&next,sizeof c)) break;
        c=next;
    }
    for (;;) {
        bool next[SETS]={0};
        for (unsigned p=0;p<a->n;p++) if (live[p])
            for (unsigned b=0;b<a->alphabet;b++) next[a->next[p][b]]=true;
        if (!memcmp(live,next,sizeof live)) break;
        memcpy(live,next,sizeof live);
    }
    for (unsigned p=0;p<a->n;p++) if (live[p])
        for (unsigned b=1;b<a->alphabet;b++)
            if (c.rep[a->next[p][0]]!=c.rep[a->next[p][b]]) return true;
    return false;
}

static bool run(const Law *l,const Catalog *e,unsigned seed,bool commands,
                unsigned max_k,const char *name,unsigned *checks)
{
    Observer a=observer(l,e,seed,commands);
    Classes level[LEVELS]={0};
    for (;;) {
        Classes next=group(&a,&level[0],true);
        if (!memcmp(&next,level,sizeof next)) break;
        level[0]=next;
    }
    for (unsigned i=1;i<LEVELS;i++) level[i]=group(&a,&level[i-1],false);
    for (unsigned k=0;k<=max_k;k++) verify(&a,level,k,name,checks);
    bool grows=linear(&a,level[0]);
    if (name) printf("Restart %s reachable=%u bits=%s\n",name,a.n,grows ? "linear":"bounded");
    return grows;
}

void restart(const Catalog *e,const Law *shift,const Law *toggle,
             const Law *branch,const Law *part)
{
    unsigned checks=0;
    CHECK(!run(shift,e,1,true,3,"shift-input",&checks));
    CHECK(run(toggle,e,1,true,3,"toggle-input",&checks));
    CHECK(run(shift,e,255,false,3,"shift-evidence",&checks));
    CHECK(run(toggle,e,255,false,3,"toggle-evidence",&checks));
    CHECK(run(branch,e,255,false,3,"branch",&checks));
    CHECK(run(part,e,255,false,3,"projected",&checks));
    unsigned growing=0;
    for (unsigned r=0;r<256;r++) for (unsigned visible=0;visible<2;visible++) {
        Law l={.n=2,.answer={0,1},.reading={0,visible}};
        for (unsigned x=0;x<2;x++) for (unsigned u=0;u<2;u++)
            l.post[x][u]=(r>>(4*x+2*u))&3;
        growing+=run(&l,e,3,false,2,NULL,&checks);
    }
    CHECK(growing==497);
    printf("Restart: %u machine states checked across delays, %u/512 binary cases need linear bits\n",
           checks,growing);
}
