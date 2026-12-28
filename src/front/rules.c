#include "front/queries.h"
#include "quad/relation.h"

/* Guards on typed records do not participate in structural unification.
 * A guard can use constant count expressions, including inherited paths.
 * Reject an unresolved obligation before accepting even an empty join. */
static bool number(Front *f, const QfNode *base, const ArithRec *rec, const X *x, int64_t *v, unsigned depth)
{
    if (depth>48) return false;
    if (x->k==X_NUM && !x->u.num.frac && !x->u.num.unit) {
        *v=x->u.num.mant;
        return *v>=Q_FMIN && *v<=Q_FMAX;
    }
    if (x->k==X_TAG) {
        for (size_t i=0; i<rec->tags.n; i++) {
            const TagPath *p=rec->tags.v+i;
            if (p->name!=x->u.name) continue;
            const QfNode *n=node_at((QfNode *)base,p->path.v,p->path.n);
            if (!n || n->type!=type_lookup(f,qf_sym(f,"%count")) || !(n->flags&NF_VALUE) ||
                n->lo!=n->hi || n->lo<Q_FMIN || n->lo>Q_FMAX) return false;
            *v=n->lo;
            return true;
        }
        return false;
    }
    int64_t a,b;
    if (x->k!=X_ARITH || !number(f,base,rec,x->u.ar.a,&a,depth+1) ||
        !number(f,base,rec,x->u.ar.b,&b,depth+1)) return false;
    switch (x->u.ar.op) {
    case '+': return !__builtin_add_overflow(a,b,v);
    case '-': return !__builtin_sub_overflow(a,b,v);
    case '*': return !__builtin_mul_overflow(a,b,v);
    default: return false;
    }
}

static bool guards(Front *f, const InstInfo *in, bool *accept)
{
    QfRecUses uses={0};
    qf_records(f,in->node,&in->ariths,&uses);
    bool ok=true;
    *accept=true;
    for (size_t i=0; ok && i<uses.n; i++) {
        const QfRecUse *use=uses.v+i;
        const QfNode *base=node_at(in->node,use->prefix.v,use->prefix.n);
        const X *x=use->rec->expr;
        int64_t a,b;
        if (!base || x->k!=X_CMP || !number(f,base,use->rec,x->u.ar.a,&a,0) ||
            !number(f,base,use->rec,x->u.ar.b,&b,0)) { ok=false; break; }
        switch (x->u.ar.op) {
        case 'e': *accept &= a==b; break;
        case 'n': *accept &= a!=b; break;
        case 'l': *accept &= a<=b; break;
        case 'g': *accept &= a>=b; break;
        case '<': *accept &= a<b; break;
        case '>': *accept &= a>b; break;
        default: ok=false; break;
        }
    }
    qf_records_free(&uses);
    return ok;
}

typedef VEC(QiMatch) Matches;

static bool ground(Front *f, QIr *ir, const QfNode *body, QiRule *rule)
{
    const QiRelations *s=ir->relations;
    uint32_t n=s->keys;
    if ((uint64_t)n*n*n>1048576) return false;
    uint32_t arc=type_lookup(f,qf_sym(f,"quad.#Arc"));
    uint32_t join=type_lookup(f,qf_sym(f,"quad.#Join"));
    uint32_t ends[]={feat_lookup(f,qf_sym(f,"quad.source")),feat_lookup(f,qf_sym(f,"quad.target"))};
    uint32_t keys[]={feat_lookup(f,qf_sym(f,"quad.left")),feat_lookup(f,qf_sym(f,"quad.right")),
                     feat_lookup(f,qf_sym(f,"quad.result"))};
    QfStore *pool=qf_store_new();
    QfNode **rows=qf_xcalloc(3*n,sizeof *rows);
    for (unsigned i=0; i<3*n; i++) {
        QfNode *values[]={qf_build_text(f->op,pool,s->names[(i%n)/s->size]),
                          qf_build_text(f->op,pool,s->names[i%s->size])};
        rows[i]=qf_build_struct(f->op,pool,arc,ends,values,2);
    }
    Matches matches={0};
    for (uint32_t x=0; x<n; x++) for (uint32_t y=0; y<n; y++) {
        QfStore *out=qf_store_new();
        for (uint32_t z=0; z<n; z++) {
            QfNode *parts[]={rows[x],rows[n+y],rows[2*n+z]};
            const QfNode *candidate=qf_build_struct(f->op,out,join,keys,parts,3);
            if (candidate && qf_unify(f->op,body,candidate,out,NULL)) {
                QiMatch t={x,y,z};
                VEC_PUSH(matches,t);
            }
        }
        qf_store_free(out);
    }
    free(rows);
    qf_store_free(pool);
    rule->length=(uint32_t)matches.n;
    if (matches.n) {
        rule->terms=qf_alloc_raw(ir->mem,matches.n*sizeof *matches.v);
        memcpy(rule->terms,matches.v,matches.n*sizeof *matches.v);
    }
    VEC_FREE(matches);
    return true;
}

static uint32_t key(QiMatch m, unsigned axis)
{
    return axis==0 ? m.left : axis==1 ? m.right : m.result;
}

static QiMatchIndex build_index(QIr *ir, const QiRule *rule, unsigned axis)
{
    QiMatchIndex index={0};
    uint32_t n=ir->relations->keys;
    index.begin=qf_alloc(ir->mem,(n+1)*sizeof *index.begin);
    if (rule->length) index.terms=qf_alloc_raw(ir->mem,rule->length*sizeof *index.terms);
    for (unsigned j=0; j<rule->length; j++) index.begin[key(rule->terms[j],axis)+1]++;
    for (unsigned j=0; j<n; j++) index.begin[j+1]+=index.begin[j];
    uint32_t *cursor=qf_xcalloc(n,sizeof *cursor);
    for (unsigned j=0; j<rule->length; j++) {
        unsigned k=key(rule->terms[j],axis);
        index.terms[index.begin[k]+cursor[k]++]=j;
    }
    free(cursor);
    return index;
}

bool qi_compile_rules(Front *f, QIr *ir, const InstInfo **order)
{
    uint32_t n=0;
    for (size_t j=0; j<f->insts.n; j++) n+=qi_has_role(f,order[j],"quad.#Rule");
    if (!n) return true;
    QiRelations *s=ir->relations;
    if (!s || n>64) {
        qf_diag(f,true,order[0]->decls.v[0]->loc,"declare base facts and at most 64 relations");
        return false;
    }
    s->rules=qf_alloc(ir->mem,n*sizeof *s->rules);
    s->order=qf_alloc(ir->mem,n*sizeof *s->order);
    const InstInfo *source[65]={0};
    for (size_t j=0; j<f->insts.n; j++) {
        const InstInfo *in=order[j];
        if (!qi_has_role(f,in,"quad.#Rule")) continue;
        const char *timing=qi_string(f,ir,in->node,"timing"), *support=qi_string(f,ir,in->node,"support");
        const QfNode *body=qi_field(f,in->node,"body");
        bool admit;
        bool immediate=timing && !strcmp(timing,"once");
        bool closure=timing && !strcmp(timing,"closure");
        bool delayed=timing && !strcmp(timing,"next");
        bool counted=support && !strcmp(support,"count");
        if (!body || !support || (!immediate && !closure && !delayed) || (strcmp(support,"presence") && !(immediate && counted)) ||
            !strcmp(in->name,"facts") || !guards(f,in,&admit)) {
            qf_diag(f,true,in->decls.v[0]->loc,"%s: unsupported relation timing, support, name or guard",in->name);
            return false;
        }
        source[s->tables]=in;
        QiRule *rule=&s->rules[s->tables++ - 1];
        rule->name=qi_keep_string(ir,in->name);
        rule->mode=delayed ? QREL_NEXT : closure ? QREL_CLOSURE : counted ? QREL_COUNT : QREL_PRESENT;
        if (admit && !ground(f,ir,body,rule)) {
            qf_diag(f,true,in->decls.v[0]->loc,"%s: join exceeds the finite match budget",in->name);
            return false;
        }
        rule->left=build_index(ir,rule,0);
        rule->right=build_index(ir,rule,1);
        rule->result=build_index(ir,rule,2);
    }
    for (unsigned t=1; t<s->tables; t++) if (qi_has_role(f,source[t],"quad.#Pipe")) {
        const char *input=qi_string(f,ir,source[t]->node,"from");
        unsigned k=qrel_find(s,input);
        if (k==QI_NONE) {
            qf_diag(f,true,source[t]->decls.v[0]->loc,"%s: unknown relation input",source[t]->name);
            return false;
        }
        s->rules[t-1].input=k;
    }
    bool done[65]={true};
    for (unsigned i=0; i<n; i++) {
        unsigned t=1;
        while (t<s->tables && (done[t] || (s->rules[t-1].mode!=QREL_NEXT &&
                !done[s->rules[t-1].input]))) t++;
        if (t==s->tables) {
            t=1;
            while (done[t]) t++;
            qf_diag(f,true,source[t]->decls.v[0]->loc,"%s: unresolved same-time rule cycle",source[t]->name);
            return false;
        }
        done[t]=true;
        s->order[i]=t;
    }
    return true;
}
