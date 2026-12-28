#include "relate.h"

enum { RULE_LIMIT=8, FACT_LIMIT=16 };
typedef struct { unsigned field,arc; } Fact;
typedef struct { uint8_t i,j,k; } Term;
typedef struct {
    const char *name,*from;
    unsigned parent;
    Rule rule;
    Term terms[ARCS*ARCS*ARCS];
    unsigned count;
} Compiled;

struct Rules {
    unsigned nf,nr,order[RULE_LIMIT];
    Fact facts[FACT_LIMIT];
    Compiled programs[RULE_LIMIT];
};

struct RelationState {
    const struct Rules *r;
    Weights base, result[RULE_LIMIT];
    RuleChange changes[ARCS*RULE_LIMIT];
};

static const QfNode *at(Front *f,const QfNode *n,const char *name)
{
    return node_arc(n,feat_lookup(f,qf_sym(f,name)));
}

static QfNode *arc(Front *f,QfStore *out,unsigned i)
{
    char a[]={(char)('a'+i/3),0}, b[]={(char)('a'+i%3),0};
    uint32_t keys[]={feat_lookup(f,qf_sym(f,"source")),feat_lookup(f,qf_sym(f,"target"))};
    QfNode *values[]={qf_build_text(f->op,out,a),qf_build_text(f->op,out,b)};
    return qf_build_struct(f->op,out,type_lookup(f,qf_sym(f,"#Arc")),keys,values,2);
}

static bool lower(Front *f,const InstInfo *in,Compiled *c)
{
    const char *timing=plan_text(f,in->node,"timing"), *support=plan_text(f,in->node,"support");
    if (!strcmp(timing,"once") && !strcmp(support,"count")) c->rule.mode=COUNTED;
    else if (strcmp(support,"presence")) return false;
    else if (!strcmp(timing,"once")) c->rule.mode=DISTINCT;
    else if (!strcmp(timing,"closure")) c->rule.mode=RECURSIVE;
    else if (!strcmp(timing,"next")) c->rule.mode=DELAYED;
    else return false;
    c->name=in->name;
    c->parent=RULE_LIMIT;
    if (is_subtype(f,in->node->type,type_lookup(f,qf_sym(f,"#Pipe")))) {
        c->from=plan_text(f,in->node,"from");
        if (!*c->from) return false;
    }
    const QfNode *body=at(f,in->node,"body");
    QfStore *out=qf_store_new();
    unsigned type=type_lookup(f,qf_sym(f,"#Join"));
    uint32_t keys[]={feat_lookup(f,qf_sym(f,"left")),feat_lookup(f,qf_sym(f,"right")),
                     feat_lookup(f,qf_sym(f,"result"))};
    QfNode *row[3][ARCS];
    for (unsigned i=0;i<3;i++) for (unsigned j=0;j<ARCS;j++) row[i][j]=arc(f,out,j);
    for (unsigned i=0;i<ARCS;i++) for (unsigned j=0;j<ARCS;j++) for (unsigned k=0;k<ARCS;k++) {
        QfNode *values[]={row[0][i],row[1][j],row[2][k]};
        QfNode *triple=qf_build_struct(f->op,out,type,keys,values,3);
        CHECK(triple);
        if (qf_unify(f->op,body,triple,out,NULL)) {
            c->rule.out[i][j]|=1u<<k;
            c->terms[c->count++]=(Term){i,j,k};
        }
    }
    qf_store_free(out);
    return true;
}

static bool fact(const Model *m,const InstInfo *in,Fact *v)
{
    Front *f=m->front;
    const char *name=plan_text(f,in->node,"field");
    unsigned i=0;
    while (i<m->outputs && strcmp(m->observe[i].name,name)) i++;
    if (i==m->outputs) return false;
    v->field=i;
    QfStore *out=qf_store_new();
    unsigned matches=0;
    for (unsigned j=0;j<ARCS;j++)
        if (qf_unify(f->op,at(f,in->node,"row"),arc(f,out,j),out,NULL)) {
            v->arc=j;
            matches++;
        }
    qf_store_free(out);
    return matches==1;
}

/* Only a temporal edge can break a current-time cycle. Its argument
 * comes from the previous snapshot, independent of evaluation order. */
static bool schedule(struct Rules *r)
{
    for (unsigned i=0;i<r->nr;i++) {
        Compiled *c=&r->programs[i];
        if (!c->from) continue;
        for (unsigned j=0;j<r->nr;j++) if (!strcmp(c->from,r->programs[j].name)) c->parent=j;
        if (c->parent==RULE_LIMIT) {
            fprintf(stderr,"%s: unknown input rule %s\n",c->name,c->from);
            return false;
        }
    }
    unsigned done=0;
    for (unsigned k=0;k<r->nr;k++) {
        unsigned i=0;
        for (;i<r->nr;i++) {
            Compiled *c=&r->programs[i];
            if (!(done&(1u<<i)) && (!c->from || c->rule.mode==DELAYED || (done&(1u<<c->parent)))) break;
        }
        if (i==r->nr) {
            fprintf(stderr,"unresolved same-time rule cycle\n");
            return false;
        }
        done|=1u<<i;
        r->order[k]=i;
    }
    return true;
}

bool compile_rules(Model *m,const InstInfo **order)
{
    Front *f=m->front;
    unsigned source=type_lookup(f,qf_sym(f,"#Fact")), rule=type_lookup(f,qf_sym(f,"#Rule"));
    for (size_t i=0;i<f->insts.n;i++) {
        const InstInfo *in=order[i];
        bool a=is_subtype(f,in->node->type,source), b=is_subtype(f,in->node->type,rule);
        if (!a && !b) continue;
        if (!m->rules) { m->rules=calloc(1,sizeof *m->rules); CHECK(m->rules); }
        struct Rules *r=m->rules;
        if (a && (r->nf==FACT_LIMIT || !fact(m,in,&r->facts[r->nf++]))) {
            fprintf(stderr,"%s: expected a named field and one ground arc on a,b,c (limit 16)\n",in->name);
            return false;
        }
        if (b && (r->nr==RULE_LIMIT || !lower(f,in,&r->programs[r->nr++]))) {
            fprintf(stderr,"%s: unsupported timing or support, or more than eight rules\n",in->name);
            return false;
        }
    }
    if (m->rules && (!m->rules->nf || !m->rules->nr)) {
        fprintf(stderr,"plan: declare both facts and rules\n");
        return false;
    }
    return !m->rules || schedule(m->rules);
}

bool admit_rules(const Model *m,const Proof *p)
{
    if (!m->rules) return true;
    for (unsigned i=0;i<m->rules->nf;i++) {
        unsigned field=m->rules->facts[i].field;
        for (unsigned j=1;j<=p->count;j++) {
            uint64_t values=project_tuples(p->result[j],1u<<field);
            if (values&(values-1)) {
                fprintf(stderr,"%s: ambiguous evidence cannot authorize a ground fact\n",m->observe[field].name);
                return false;
            }
        }
    }
    return true;
}

void explain_rules(const Model *m,FILE *out)
{
    if (!m->rules) return;
    const char *modes[]={"count","distinct","least-fixed-point","previous-boundary"};
    for (unsigned i=0;i<m->rules->nr;i++) {
        const Compiled *c=&m->rules->programs[i];
        fprintf(out,"rule %s operation=%s terms=%u input=%s\n",c->name,modes[c->rule.mode],c->count,c->from ? c->from:"facts");
    }
}

RelationState *new_relations(const Model *m)
{
    if (!m->rules) return NULL;
    RelationState *s=calloc(1,sizeof *s);
    CHECK(s);
    s->r=m->rules;
    return s;
}

size_t relation_size(void) { return sizeof(RelationState); }

static void tell(const struct Rules *r,Weights *bag,unsigned fields,uint64_t tuples,int weight)
{
    if (!tuples) return;
    /* The compiler proved that all alternatives agree on the fact bits. */
    unsigned row=take_bit(&tuples)&fields;
    for (unsigned i=0;i<r->nf;i++) {
        Fact f=r->facts[i];
        if (row&(1u<<f.field)) bag->n[f.arc]+=weight;
    }
}

static Weights set(unsigned bits)
{
    Weights w={0};
    for (unsigned i=0;i<ARCS;i++) w.n[i]=bits>>i&1;
    return w;
}

static uint64_t find(const Row *rows,unsigned n,unsigned lane)
{
    unsigned i=0,j=n;
    while (i<j) {
        unsigned k=i+(j-i)/2;
        if (rows[k].lane<lane) i=k+1;
        else j=k;
    }
    return i<n && rows[i].lane==lane ? rows[i].tuples:0;
}

static void contribute(RelationState *s,const Engine *e,const Frame *f)
{
    unsigned n;
    const Row *rows=current_view(e,&n);
    for (unsigned i=0;i<f->count;i++) {
        const Delta *d=&f->changes[i];
        uint64_t now=find(rows,n,d->lane);
        tell(s->r,&s->base,f->previous_fields,(now&~d->add)|d->remove,-1);
        tell(s->r,&s->base,f->fields,now,1);
    }
}

/* Count every contribution before evaluating a join. Two witnesses
 * in different partitions can jointly support one result. */
void publish_partitions(RelationState *s,const Engine *const *parts,const Frame *frames,unsigned n,
                        Frame *f,bool advance)
{
    Weights before=s->base;
    for (unsigned i=0;i<n;i++) contribute(s,parts[i],&frames[i]);
    Weights prior[RULE_LIMIT];
    memcpy(prior,s->result,sizeof prior);
    f->relations=s->changes;
    for (unsigned z=0;z<s->r->nr;z++) {
        unsigned j=s->r->order[z];
        const Compiled *c=&s->r->programs[j];
        Weights a=c->from ? set(presence(prior[c->parent])):before;
        Weights b=c->from ? set(presence(s->result[c->parent])):s->base;
        Weights delta;
        for (unsigned k=0;k<ARCS;k++) delta.n[k]=b.n[k]-a.n[k];
        Weights old=s->result[j], fresh=old;
        if (c->rule.mode==DELAYED) {
            if (advance) {
                unsigned prev=f->tick==1 ? 273:presence(old);
                fresh=set(step_rule(&c->rule,prev,presence(a)));
            }
        } else if (c->rule.mode==RECURSIVE) {
            fresh=set(revise(&c->rule,presence(a),presence(old),presence(b)).after);
        } else {
            /* J(d,old) + J(new,d) includes the simultaneous cross term. */
            for (unsigned k=0;k<c->count;k++) {
                Term t=c->terms[k];
                fresh.n[t.k]+=delta.n[t.i]*a.n[t.j]+b.n[t.i]*delta.n[t.j];
            }
        }
        s->result[j]=fresh;
        for (unsigned i=0;i<ARCS;i++) {
            CHECK(fresh.n[i]>=0);
            int64_t change=c->rule.mode==DISTINCT ? (fresh.n[i]>0)-(old.n[i]>0):fresh.n[i]-old.n[i];
            if (change) s->changes[f->nrelations++]=(RuleChange){c->name,i,change};
        }
    }
}

void publish_relations(RelationState *s,const Engine *e,Frame *f,bool advance)
{
    publish_partitions(s,&e,f,1,f,advance);
}

void check_relations(RelationState *s,const Engine *e,const Frame *f,bool advance)
{
    /* Full projection from the independently checked world view. */
    unsigned n,seen=0;
    const Row *rows=current_view(e,&n);
    Weights fresh={0};
    for (unsigned i=0;i<n;i++) tell(s->r,&fresh,f->fields,rows[i].tuples,1);
    Weights prior[RULE_LIMIT];
    memcpy(prior,s->result,sizeof prior);
    for (unsigned z=0;z<s->r->nr;z++) {
        unsigned j=s->r->order[z];
        const Compiled *c=&s->r->programs[j];
        Weights a=c->from ? set(presence(prior[c->parent])):s->base;
        Weights b=c->from ? set(presence(s->result[c->parent])):fresh;
        Weights old=s->result[j], expected;
        if (c->rule.mode==RECURSIVE) expected=set(close_rule(&c->rule,presence(b)));
        else if (c->rule.mode==DELAYED) {
            Weights prev=f->tick==1 ? set(273):old;
            expected=advance ? set(presence(join_counts(&c->rule,prev,a))):old;
        } else {
            expected=join_counts(&c->rule,b,b);
            if (c->rule.mode==DISTINCT) expected=set(presence(expected));
        }
        for (unsigned i=0;i<ARCS;i++) if (expected.n[i]!=old.n[i]) {
            CHECK(seen<f->nrelations);
            RuleChange d=f->relations[seen++];
            CHECK(d.name==c->name && d.arc==i && d.change==expected.n[i]-old.n[i]);
        }
        s->result[j]=expected;
    }
    CHECK(seen==f->nrelations);
    s->base=fresh;
}
