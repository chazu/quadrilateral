#include "shape.h"
#include <time.h>

static const QfNode *child(Front *f,const QfNode *node,const char *path)
{
    unsigned feature=feat_lookup(f,qf_sym(f,path));
    return feature==QF_BOTTOM ? NULL:node_arc(node,feature);
}

static const QfNode *instance(Front *f,const char *name)
{
    unsigned i=qf_instance(f,name);
    return i==QF_BOTTOM ? NULL:f->insts.v[i].node;
}

/* In this profile a direct alias is the only equality. Accept exactly
 * one shared input coordinate. Project the remaining two in either order. */
bool recognize(Front *f,const char *name,Shape *out)
{
    RuleMode mode;
    if (!contract(f,name,&mode) || mode!=COUNTED) return false;
    unsigned id=qf_instance(f,name);
    if (id==QF_BOTTOM) return false;
    InstInfo *in=&f->insts.v[id];
    const QfNode *program=in->node;
    if (!is_subtype(f,program->type,type_lookup(f,qf_sym(f,"#Program")))) return false;
    QfRecUses uses={0};
    qf_records(f,in->node,&in->ariths,&uses);
    bool plain=!uses.n;
    qf_records_free(&uses);
    if (!plain) return false;
    const QfNode *clause=child(f,program,"body");
    if (!clause || clause->narcs!=3) return false;
    const char *names[]={"left","right","result"};
    const QfNode *v[3][2];
    for (unsigned i=0;i<3;i++) {
        const QfNode *row=child(f,clause,names[i]);
        if (!row || row->narcs!=2) return false;
        for (unsigned j=0;j<2;j++) {
            const QfNode *leaf=child(f,row,j ? "target":"source");
            if (!leaf || leaf->type!=f->ttext || !(leaf->flags&NF_VALUE) ||
                leaf->lo!=Q_NINF || leaf->hi!=Q_INF) return false;
            v[i][j]=leaf;
        }
        if (v[i][0]==v[i][1]) return false;
    }
    for (unsigned a=0;a<2;a++) for (unsigned b=0;b<2;b++) if (v[0][a]==v[1][b]) {
        const QfNode *x=v[0][1-a], *y=v[1][1-b];
        if (x==y) return false;
        if (v[2][0]==x && v[2][1]==y) *out=(Shape){!a,b};
        else if (v[2][0]==y && v[2][1]==x) *out=(Shape){!b,a};
        else return false;
        return true;
    }
    return false;
}

static unsigned index_of(unsigned i,unsigned j,bool transpose)
{
    return transpose ? 3*j+i:3*i+j;
}

static Weights matrix(Shape q,Weights a)
{
    Weights out={0};
    for (unsigned i=0;i<3;i++) for (unsigned k=0;k<3;k++) for (unsigned j=0;j<3;j++)
        out.n[3*i+j]+=a.n[index_of(i,k,q.left)]*a.n[index_of(k,j,q.right)];
    return out;
}

typedef struct {
    Front *f;
    const QfNode *clause,*args[ARCS][ARCS],*atoms[NODES];
    unsigned result,source,target;
    Rule table;
    Shape shape;
} Comparison;

static unsigned label(const Comparison *c,const QfNode *n)
{
    CHECK(n);
    for (unsigned i=0;i<NODES;i++) if (ext_equal(c->f,c->atoms[i],n)) return i;
    CHECK(0);
    return 0;
}

/* Ground pairs are ready before the timer. One unification tests
 * compatibility and projects both concrete result coordinates. */
static Weights direct(const Comparison *c,Weights a)
{
    QfStore *out=qf_store_new();
    Weights result={0};
    for (unsigned i=0;i<ARCS;i++) if (a.n[i])
        for (unsigned j=0;j<ARCS;j++) if (a.n[j]) {
            const QfNode *n=qf_unify(c->f->op,c->clause,c->args[i][j],out,NULL);
            if (!n) continue;
            const QfNode *row=node_arc(n,c->result);
            unsigned x=label(c,node_arc(row,c->source)), y=label(c,node_arc(row,c->target));
            result.n[3*x+y]+=a.n[i]*a.n[j];
        }
    qf_store_free(out);
    return result;
}

static double now(void)
{
    struct timespec t;
    CHECK(!clock_gettime(CLOCK_MONOTONIC,&t));
    return t.tv_sec+t.tv_nsec*1e-9;
}

enum { DIRECT, TABLE, MATRIX, METHODS, SAMPLES=512, TRIALS=7 };

static double median(double *v)
{
    for (unsigned i=1;i<TRIALS;i++) for (unsigned j=i;j && v[j]<v[j-1];j--) {
        double tmp=v[j];
        v[j]=v[j-1];
        v[j-1]=tmp;
    }
    return v[TRIALS/2];
}

static void compare(Comparison *c,const char *name,bool bench)
{
    c->clause=child(c->f,instance(c->f,name),"body");
    double compile[TRIALS], plan[TRIALS];
    for (unsigned i=0;i<TRIALS;i++) {
        double start=now();
        CHECK(lower_rule(c->f,name,&c->table) && c->table.mode==COUNTED);
        compile[i]=(now()-start)*1e6;
        start=now();
        unsigned repeat=bench ? 128:1;
        for (unsigned j=0;j<repeat;j++) CHECK(recognize(c->f,name,&c->shape));
        plan[i]=(now()-start)*1e6/repeat;
    }
    Weights inputs[SAMPLES];
    for (unsigned s=0;s<SAMPLES;s++) {
        Weights *a=&inputs[s];
        for (unsigned i=0;i<ARCS;i++) a->n[i]=(s>>i&1)*(1+(i+s)%2);
        Weights x=direct(c,*a), y=join_counts(&c->table,*a,*a), z=matrix(c->shape,*a);
        CHECK(!memcmp(x.n,y.n,sizeof x.n) && !memcmp(x.n,z.n,sizeof x.n));
    }
    if (!bench) return;
    double times[METHODS][TRIALS];
    uint64_t reference=0;
    for (unsigned t=0;t<TRIALS;t++) for (unsigned j=0;j<METHODS;j++) {
        unsigned m=(t+j)%METHODS;
        uint64_t sum=0;
        unsigned repeat=m==DIRECT ? 1:m==TABLE ? 32:256;
        double begin=now();
        for (unsigned pass=0;pass<repeat;pass++) for (unsigned s=0;s<SAMPLES;s++) {
            Weights a=inputs[(s+pass)%SAMPLES];
            Weights result=m==DIRECT ? direct(c,a):m==TABLE ? join_counts(&c->table,a,a):matrix(c->shape,a);
            for (unsigned i=0;i<ARCS;i++) sum+=(i+1)*result.n[i];
        }
        times[m][t]=(now()-begin)*1e9/SAMPLES/repeat;
        if (!j && !t) reference=sum;
        CHECK(sum==reference*repeat);
    }
    printf("Shape %s: setup_us table=%.2f paths=%.2f query_ns unify=%.1f table=%.1f matrix=%.1f\n",
           name,median(compile),median(plan),median(times[DIRECT]),median(times[TABLE]),median(times[MATRIX]));
}

void shape(void)
{
    Buf extra={0};
    for (unsigned i=0;i<ARCS;i++) for (unsigned j=0;j<ARCS;j++)
        qf_buf_printf(&extra,"args%u%u: #Join & {left:arc%u,right:arc%u}\n",i,j,i,j);
    Front *f=programs(extra.s);
    qf_buf_free(&extra);
    Comparison c={.f=f,.result=feat_lookup(f,qf_sym(f,"result")),
                  .source=feat_lookup(f,qf_sym(f,"source")),.target=feat_lookup(f,qf_sym(f,"target"))};
    for (unsigned i=0;i<ARCS;i++) for (unsigned j=0;j<ARCS;j++) {
        char name[32];
        snprintf(name,sizeof name,"args%u%u",i,j);
        c.args[i][j]=instance(f,name);
    }
    for (unsigned i=0;i<NODES;i++) {
        char name[32];
        snprintf(name,sizeof name,"arc%u",3*i);
        c.atoms[i]=node_arc(instance(f,name),c.source);
    }
    const char *names[]={"paths","peers","fork","back"};
    for (unsigned i=0;i<4;i++) compare(&c,names[i],getenv("QUAD_RULE_BENCH")!=NULL);
    CHECK(!recognize(f,"freeOutput",&c.shape) && !recognize(f,"restricted",&c.shape));
    CHECK(!recognize(f,"reach",&c.shape) && !recognize(f,"partialMode",&c.shape));
    puts("Shapes: 2048 weighted queries agree, constant and free result rejected");
    qf_free(f);
}
