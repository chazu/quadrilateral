#include "check.h"


/* Exact identification from a command suffix, optionally retaining the
 * initial and every subsequent public bit. This is a passive observer.
 * The observed system itself must still produce that bit. */
enum { N=4, ROWS=32, PAIRS=16, BLIND=0, SEEN=1, NEVER=99 };
static int src(int i) { return i>>3; }
static int dst(int i) { return i&3; }
static int cmd(int i) { return (i>>2)&1; }
static unsigned bit(int i) { return 1u<<i; }
static int pair(int x,int y) { return x*N+y; }
static bool multiple(unsigned m) { return (m & (m-1))!=0; }

static const QfNode *instance(Front *f,const char *name)
{
    uint32_t id=qf_instance(f,name);
    CHECK(id!=QF_BOTTOM);
    return f->insts.v[id].node;
}

static const QfNode *get(Front *f,const char *stem,int i)
{
    char name[48];
    snprintf(name,sizeof name,"%s%d",stem,i);
    return instance(f,name);
}

typedef struct {
    unsigned join[2][ROWS];
    int sign[2][ROWS];
} Index;

static Index compile_index(void)
{
    Buf s={0};
    const char *v[]={"false","true"};
    for (int i=0;i<ROWS;i++) {
        int a=src(i), b=dst(i);
        qf_buf_printf(&s,"e%d: #Step & {old:{visible:%s,hidden:%s},command:%s,new:{visible:%s,hidden:%s}}\n",
                      i,v[a>>1],v[a&1],v[cmd(i)],v[b>>1],v[b&1]);
        qf_buf_printf(&s,"l%d: #Twin & {left:e%d}\nr%d: #Twin & {right:e%d}\ns%d: #Seen & {left:e%d}\n",
                      i,i,i,i,i,i);
        qf_buf_printf(&s,"a%d: #Notice & {change:\"insert\",row:e%d}\nd%d: #Notice & {change:\"retract\",row:e%d}\n",i,i,i,i);
    }
    Front *f=load_source("proto/observations/recovery.quad",s.s);
    qf_buf_free(&s);
    QfStore *out=qf_store_new();
    Index idx={0};
    for (int mode=0;mode<2;mode++) for (int i=0;i<ROWS;i++) {
        const QfNode *left=get(f,mode ? "s":"l",i);
        for (int j=0;j<ROWS;j++) {
            bool ok=qf_unify(f->op,left,get(f,"r",j),out,NULL)!=NULL;
            CHECK(ok==(cmd(i)==cmd(j) && (!mode ||
                  (src(i)/2==src(j)/2 && dst(i)/2==dst(j)/2))));
            if (ok) idx.join[mode][i]|=bit(j);
        }
        const QfNode *notice=get(f,mode ? "a":"d",i);
        bool ins=qf_unify(f->op,notice,instance(f,"addRow"),out,NULL)!=NULL;
        bool del=qf_unify(f->op,notice,instance(f,"dropRow"),out,NULL)!=NULL;
        CHECK(ins!=del && ins==mode);
        idx.sign[mode][i]=ins ? 1:-1;
    }
    qf_store_free(out);
    qf_free(f);
    return idx;
}

/* A graph edge is present while any command supports it. Apply the
 * entire relation edit atomically before computing the new horizon. */
typedef struct {
    unsigned rows, out[2][PAIRS];
    int count[2][PAIRS][PAIRS];
    uint64_t joins, retained, self;
} Graph;

static void adjust(Graph *g,const Index *idx,int i,int j,int weight)
{
    for (int m=0;m<2;m++) if (idx->join[m][i]&bit(j)) {
        int a=pair(src(i),src(j)), b=pair(dst(i),dst(j));
        int n=(g->count[m][a][b]+=weight);
        CHECK(n>=0 && n<=2);
        if (n) g->out[m][a]|=bit(b);
        else g->out[m][a]&=~bit(b);
        g->joins++;
        g->retained+=weight<0 && n>0;
        g->self+=i==j;
    }
}

static void edit(Graph *g,const Index *idx,unsigned rows)
{
    unsigned delta=g->rows^rows;
    for (int i=0;i<ROWS;i++) if (delta&bit(i)) {
        int weight=idx->sign[!!(rows&bit(i))][i];
        g->rows&=~bit(i);
        for (int j=0;j<ROWS;j++) if (g->rows&bit(j)) {
            adjust(g,idx,i,j,weight);
            adjust(g,idx,j,i,weight);
        }
        adjust(g,idx,i,i,weight);
        if (weight>0) g->rows|=bit(i);
    }
    CHECK(g->rows==rows);
}

/* Start with every indistinguishable pair. The image descends under
 * inclusion. Keep diagonal pairs since branching can split one again. */
static int depth(const Graph *g,int n,int mode)
{
    unsigned set=0, diagonal=0;
    for (int x=0;x<n;x++) for (int y=0;y<n;y++) {
        if (!mode || x/2==y/2) set|=bit(pair(x,y));
        if (x==y) diagonal|=bit(pair(x,y));
    }
    for (int h=0;h<=PAIRS;h++) {
        if (!(set&~diagonal)) return h;
        unsigned next=0;
        for (int i=0;i<PAIRS;i++) if (set&bit(i)) next|=g->out[mode][i];
        CHECK(!(next&~set));
        if (set==next) return NEVER;
        set=next;
    }
    CHECK(0);
    return NEVER;
}

/* Independent observer. Store all nonempty subsets of each posterior.
 * Downward closure preserves the existence of an ambiguous answer. */
static unsigned subsets(unsigned set)
{
    unsigned family=0;
    for (unsigned k=set;k;k=(k-1)&set) family|=bit(k);
    return family;
}

static int oracle(unsigned rows,int n,int mode)
{
    unsigned universe=bit(n)-1;
    unsigned family=mode ? subsets(universe&3)|subsets(universe&12):subsets(universe);
    for (int h=0;h<=PAIRS;h++) {
        bool ambiguous=false;
        unsigned next=0;
        for (unsigned set=1;set<=universe;set++) if (family&bit(set)) {
            ambiguous|=multiple(set);
            for (int u=0;u<2;u++) {
                unsigned post=0;
                for (int x=0;x<n;x++) if (set&bit(x))
                    post|=(rows>>(8*x+4*u))&15;
                if (mode) next|=subsets(post&3)|subsets(post&12);
                else next|=subsets(post);
            }
        }
        if (!ambiguous) return h;
        CHECK(!(next&~family));
        if (next==family) return NEVER;
        family=next;
    }
    CHECK(0);
    return NEVER;
}

static void family(const Index *idx,int n,bool branching)
{
    int radix=branching ? (1<<n)-1:n, size=1;
    for (int i=0;i<2*n;i++) size*=radix;
    Graph graph={0};
    int plain=0, with=0, shorter=0, max[2]={0}, changed=0, lost=0, old=NEVER;
    uint64_t rebuild=0;
    for (int i=0;i<size;i++) {
        int code=i;
        unsigned rows=0;
        for (int col=0;col<2*n;col++,code/=radix) {
            int digit=code%radix;
            rows|=(branching ? (unsigned)digit+1:bit(digit))<<(4*col);
        }
        edit(&graph,idx,rows);
        int h[2];
        for (int m=0;m<2;m++) {
            h[m]=depth(&graph,n,m);
            CHECK(h[m]==oracle(rows,n,m));
            if (h[m]!=NEVER && h[m]>max[m]) max[m]=h[m];
            for (int a=0;a<PAIRS;a++) for (int b=0;b<PAIRS;b++) {
                int count=0;
                for (int u=0;u<2;u++) {
                    int x=8*(a/N)+4*u+b/N, y=8*(a%N)+4*u+b%N;
                    count+=!!((rows&bit(x)) && (rows&bit(y)) && (idx->join[m][x]&bit(y)));
                }
                CHECK(count==graph.count[m][a][b] && !!(graph.out[m][a]&bit(b))==!!count);
                rebuild+=count;
            }
        }
        CHECK(h[SEEN]<=h[BLIND]);
        plain+=h[BLIND]!=NEVER;
        with+=h[SEEN]!=NEVER;
        shorter+=h[SEEN]<h[BLIND] && h[BLIND]!=NEVER;
        changed+=i && old!=h[SEEN];
        lost+=old!=NEVER && h[SEEN]==NEVER;
        old=h[SEEN];
    }
    edit(&graph,idx,0);
    CHECK(graph.self && graph.retained);
    for (int m=0;m<2;m++) for (int a=0;a<PAIRS;a++) CHECK(!graph.out[m][a]);
    printf("Recovery n=%d laws=%d commands=%d observed=%d rescued=%d shorter=%d max=%d/%d changed=%d lost=%d joins=%llu rebuild=%llu retained=%llu\n",
           n,size,plain,with,with-plain,shorter,max[0],max[1],changed,lost,
           (unsigned long long)graph.joins,(unsigned long long)rebuild,(unsigned long long)graph.retained);
}

/* A one-bit observation of a two-bit rotation reveals the other bit
 * a tick later. Adding a second hidden successor invalidates that proof.
 * Even starting from a known state, one trajectory may now split. */
static void witnesses(const Index *idx)
{
    Graph g={0};
    unsigned rows=0;
    for (int i=0;i<N;i++) for (int u=0;u<2;u++)
        rows|=bit(8*i+4*u+2*(i&1)+i/2);
    edit(&g,idx,rows);
    CHECK(depth(&g,N,BLIND)==NEVER && depth(&g,N,SEEN)==1);
    edit(&g,idx,rows|bit(1));
    CHECK(depth(&g,N,SEEN)==NEVER);
    CHECK(g.out[SEEN][pair(0,0)]&bit(pair(0,1)));
    edit(&g,idx,rows);
    CHECK(depth(&g,N,SEEN)==1);
    /* Two different commands support the same 0 -> 0 pair edge. */
    CHECK(g.count[SEEN][0][0]==2);
    edit(&g,idx,rows&~bit(0));
    CHECK(g.count[SEEN][0][0]==1 && (g.out[SEEN][0]&1));
}

void recovery(void)
{
    Index idx=compile_index();
    witnesses(&idx);
    family(&idx,4,false);
    family(&idx,3,true);
    trace_cost(getenv("QUAD_TRACE_BENCH")!=NULL);
}
