#include "rules.h"

static const QfNode *get(Front *f,const char *name)
{
    uint32_t i=qf_instance(f,name);
    return i==QF_BOTTOM ? NULL:f->insts.v[i].node;
}

Front *programs(const char *extra)
{
    Buf src={0};
    for (unsigned i=0;i<ARCS;i++)
        qf_buf_printf(&src,"arc%u: #Arc & {source:\"%c\",target:\"%c\"}\n",i,'a'+i/3,'a'+i%3);
    for (unsigned i=0;i<ARCS;i++) for (unsigned j=0;j<ARCS;j++) for (unsigned k=0;k<ARCS;k++)
        qf_buf_printf(&src,"triple%u%u%u: #Join & {left:arc%u,right:arc%u,result:arc%u}\n",i,j,k,i,j,k);
    if (extra) qf_buf_puts(&src,extra);
    Front *f=load_source("proto/interfaces/rules.quad",src.s);
    qf_buf_free(&src);
    return f;
}

static const QfNode *triple(Front *f,unsigned i,unsigned j,unsigned k)
{
    char key[48];
    snprintf(key,sizeof key,"triple%u%u%u",i,j,k);
    return get(f,key);
}

static const QfNode *body(Front *f,const QfNode *program)
{
    return node_arc(program,feat_lookup(f,qf_sym(f,"body")));
}

/* Use the actual unifier to check both the execution mode and every
 * compatible assignment. Runtime evaluation has no field-name tests. */
bool contract(Front *f,const char *name,RuleMode *mode)
{
    const QfNode *program=get(f,name);
    if (!program || !is_subtype(f,program->type,type_lookup(f,qf_sym(f,"#Program")))) return false;
    if (!structural_only(f,&f->insts.v[qf_instance(f,name)])) return false;
    QfStore *out=qf_store_new();
    const char *modes[]={"counted","distinct","recursive","delayed","countedClosure","countedDelay"};
    unsigned matched=0,index=0;
    for (unsigned i=0;i<6;i++) if (qf_unify(f->op,program,get(f,modes[i]),out,NULL)) {
        index=i;
        matched++;
    }
    qf_store_free(out);
    if (matched!=1 || index>=4) return false;
    *mode=(RuleMode)index;
    return true;
}

bool lower_rule(Front *f,const char *name,Rule *rule)
{
    Rule r={0};
    if (!contract(f,name,&r.mode)) return false;
    QfStore *out=qf_store_new();
    const QfNode *clause=body(f,get(f,name));
    for (unsigned i=0;i<ARCS;i++) for (unsigned j=0;j<ARCS;j++) for (unsigned k=0;k<ARCS;k++)
        if (qf_unify(f->op,clause,triple(f,i,j,k),out,NULL)) r.out[i][j]|=1u<<k;
    *rule=r;
    qf_store_free(out);
    return true;
}

/* The finite sweep bounds input weights by two. Joins of signed changes
 * use the same bilinear map. Threshold only consolidated counts. */
Weights join_counts(const Rule *rule,Weights left,Weights right)
{
    Weights result={0};
    for (unsigned i=0;i<ARCS;i++) if (left.n[i])
        for (unsigned j=0;j<ARCS;j++) if (right.n[j] && rule->out[i][j])
            for (unsigned k=0;k<ARCS;k++) if (rule->out[i][j]&(1u<<k))
                result.n[k]+=left.n[i]*right.n[j];
    return result;
}

unsigned presence(Weights counts)
{
    unsigned s=0;
    for (unsigned i=0;i<ARCS;i++) {
        CHECK(counts.n[i]>=0);
        if (counts.n[i]) s|=1u<<i;
    }
    return s;
}

static Weights oracle(Weights a,bool common)
{
    Weights result={0};
    for (unsigned x=0;x<3;x++) for (unsigned y=0;y<3;y++) for (unsigned z=0;z<3;z++)
        result.n[3*x+z]+=a.n[3*x+y]*a.n[common ? 3*z+y:3*y+z];
    return result;
}

static Weights decode(unsigned code)
{
    Weights a={0};
    for (unsigned i=0;i<ARCS;i++,code/=3) a.n[i]=code%3;
    return a;
}

static bool equal(Weights a,Weights b)
{
    return !memcmp(a.n,b.n,sizeof a.n);
}

static void edits(const Rule *r,bool common)
{
    unsigned checked=0, retained=0, wrong=0, presence_errors=0;
    for (unsigned i=0;i<19683;i++) {
        Weights a=decode(i), old=join_counts(r,a,a);
        CHECK(equal(old,oracle(a,common)));
        /* Every single insertion or retraction and one simultaneous
         * replacement of all slots. Keep duplicate rows. */
        for (unsigned j=0;j<=2*ARCS;j++) {
            Weights b=a;
            if (j==2*ARCS) b=decode(19682-i);
            else {
                int amount=j%2 ? 1:-1;
                int64_t *n=&b.n[j/2];
                if (*n+amount<0 || *n+amount>2) continue;
                *n+=amount;
            }
            Weights d;
            for (unsigned k=0;k<ARCS;k++) d.n[k]=b.n[k]-a.n[k];
            Weights l=join_counts(r,d,a), right=join_counts(r,a,d), cross=join_counts(r,d,d);
            Weights result=old, linear=old, expected=oracle(b,common);
            for (unsigned k=0;k<ARCS;k++) {
                linear.n[k]+=l.n[k]+right.n[k];
                result.n[k]=linear.n[k]+cross.n[k];
                retained+=old.n[k]>result.n[k] && result.n[k]>0;
            }
            CHECK(equal(result,expected));
            wrong+=!equal(linear,expected);
            unsigned was=presence(old), now=presence(result);
            unsigned added=now&~was, removed=was&~now;
            CHECK(((was&~removed)|added)==presence(expected));
            unsigned signs_only=was;
            for (unsigned k=0;k<ARCS;k++)
                if (old.n[k]>result.n[k]) signs_only&=~(1u<<k);
                else if (old.n[k]<result.n[k]) signs_only|=1u<<k;
            presence_errors+=signs_only!=now;
            checked++;
        }
    }
    CHECK(retained && wrong && presence_errors);
    printf("Rule %s: edits=%u support survived=%u omitted cross=%u signs alone=%u\n",
           common ? "peers":"paths",checked,retained,wrong,presence_errors);
}

void primitives(void)
{
    Front *f=programs(NULL);
    Rule paths, peers, pairs, alternatives, invalid;
    CHECK(lower_rule(f,"paths",&paths) && paths.mode==COUNTED);
    CHECK(lower_rule(f,"peers",&peers) && peers.mode==COUNTED);
    CHECK(lower_rule(f,"pairs",&pairs) && pairs.mode==DISTINCT);
    CHECK(lower_rule(f,"alternatives",&alternatives) && alternatives.mode==DISTINCT);
    CHECK(!lower_rule(f,"partialMode",&invalid));
    /* The guard says 2 <= 1. Structural matching still admits 27
     * triples, so the entire evaluation contract must refuse it. */
    QfStore *out=qf_store_new();
    const QfNode *unsafe=body(f,get(f,"guarded"));
    unsigned unsupported=0;
    for (unsigned i=0;i<ARCS;i++) for (unsigned j=0;j<ARCS;j++) for (unsigned k=0;k<ARCS;k++)
        unsupported+=qf_unify(f->op,unsafe,triple(f,i,j,k),out,NULL)!=NULL;
    qf_store_free(out);
    CHECK(unsupported==27 && !lower_rule(f,"guarded",&invalid));
    CHECK(!lower_rule(f,"unspecified",&invalid) && !lower_rule(f,"unbounded",&invalid));
    for (unsigned i=0;i<ARCS;i++) for (unsigned j=0;j<ARCS;j++) {
        unsigned k=3*(i/3);
        CHECK(paths.out[i][j]==(i%3==j/3 ? 1u<<(k+j%3):0));
        CHECK(peers.out[i][j]==(i%3==j%3 ? 1u<<(k+j/3):0));
        CHECK(paths.out[i][j]==pairs.out[i][j]);
        CHECK(alternatives.out[i][j]==(7u<<(3*(i%3))));
    }
    edits(&paths,false);
    edits(&peers,true);
    qf_free(f);
}

/* A watch supplies exactly one ground fact when true. Its instance
 * name and the order of declarations have no meaning to the join. */
bool evidence(Front *f,const char *key,unsigned *arc)
{
    const QfNode *w=get(f,key);
    if (!w || !is_subtype(f,w->type,type_lookup(f,qf_sym(f,"#Evidence")))) return false;
    if (!structural_only(f,&f->insts.v[qf_instance(f,key)])) return false;
    const QfNode *row=node_arc(w,feat_lookup(f,qf_sym(f,"row")));
    QfStore *out=qf_store_new();
    unsigned matches=0;
    for (unsigned i=0;i<ARCS;i++) {
        char name[32];
        snprintf(name,sizeof name,"arc%u",i);
        if (qf_unify(f->op,row,get(f,name),out,NULL)) { *arc=i; matches++; }
    }
    qf_store_free(out);
    return matches==1;
}
