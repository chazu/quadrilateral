#include "front/queries.h"
#include "observe/word.h"

/* Each variable has one four-bit exponent. Refuse an expansion before
 * exponent overflow or loss of a term. Coefficients wrap by definition. */
static bool add(QiPolynomial *p, uint32_t powers, uint32_t c)
{
    if (!c) return true;
    unsigned i=0;
    while (i<p->n && p->v[i].powers!=powers) i++;
    if (i==p->n) {
        if (p->n==QX_TERMS) return false;
        p->v[p->n++]=(QiTerm){powers,c};
    } else if (!(p->v[i].coefficient+=c)) p->v[i]=p->v[--p->n];
    return true;
}

static bool combine(QiPolynomial *p, const QiPolynomial *a, const QiPolynomial *b, int op)
{
    if (op=='+' || op=='-') {
        *p=*a;
        for (unsigned i=0; i<b->n; i++) {
            QiTerm m=b->v[i];
            if (!add(p,m.powers,op=='+' ? m.coefficient : 0u-m.coefficient)) return false;
        }
        return true;
    }
    if (op!='*') return false;
    for (unsigned i=0; i<a->n; i++) for (unsigned j=0; j<b->n; j++) {
        QiTerm x=a->v[i], y=b->v[j];
        for (unsigned k=0; k<VARS; k++)
            if (degree(x.powers,k)+degree(y.powers,k)>15) return false;
        if (!add(p,x.powers+y.powers,x.coefficient*y.coefficient)) return false;
    }
    return true;
}

/* References are resolved by node identity after unification. The same
 * tap may be reached by several paths or named by distinct fields. */
typedef struct {
    QfNode *root;
    const QfNode *role[VARS];
    uint32_t count;
    QfRecUses uses;
    const QfRecUse *use;
    const X *eq;
    unsigned reads;
    const char *error;
    QiInstruction program[WORD_OPS];
    unsigned size;
} Context;

static bool word(const Context *c, const QfNode *v)
{
    return v && v->type==c->count && (v->flags&NF_VALUE) && v->lo==Q_NINF && v->hi==Q_INF;
}

static bool literal(const Context *c, const QfNode *v)
{
    return v && v->type==c->count && (v->flags&NF_VALUE) && v->lo==v->hi &&
           v->lo>Q_NINF && v->hi<Q_INF;
}

static bool tap_type(Front *f, uint32_t type)
{
    uint32_t tap=type_lookup(f,qf_sym(f,"quad.#Tap"));
    uint32_t local=type_lookup(f,qf_sym(f,"#Tap"));
    return is_subtype(f,type,tap) || (local!=QF_BOTTOM && is_subtype(f,type,local));
}

static const char *bind(Context *c, Front *f, const InstInfo *in)
{
    *c=(Context){.count=type_lookup(f,qf_sym(f,"%count"))};
    if (!in || (!qi_has_role(f,in,"quad.#Word32") && !qi_has_role(f,in,"#Word32")) ||
        qi_has_role(f,in,"quad.#Phenomenon")) return "expected a separate #Word32 data declaration";
    c->root=in->node;
    c->role[NEXT]=qi_field(f,c->root,"next");
    c->role[DRIVE]=qi_field(f,c->root,"drive");
    for (unsigned i=0; i<c->root->narcs; i++) {
        const QfNode *obj=c->root->arcs[i].val;
        if (!tap_type(f,obj->type)) continue;
        const QfNode *off=qi_field(f,obj,"offset"), *v=qi_field(f,obj,"value");
        if (!literal(c,off) || off->lo < -QX_RADIUS || off->lo>QX_RADIUS) return "unknown or distant tap";
        unsigned k=(unsigned)(QX_RADIUS+off->lo);
        if (c->role[k] && c->role[k]!=v) return "duplicate offset";
        c->role[k]=v;
    }
    for (unsigned i=0; i<VARS; i++) if (c->role[i] || i>=DRIVE) {
        if (!word(c,c->role[i])) return "constrained role";
        for (unsigned j=0; j<i; j++) if (c->role[i]==c->role[j]) return "aliased roles";
    }
    qf_records(f,c->root,&in->ariths,&c->uses);
    if (c->uses.n!=1) return "need one relation";
    c->use=&c->uses.v[0];
    c->eq=c->use->rec->expr;
    if (c->eq->k!=X_CMP || c->eq->u.ar.op!='e') return "need equality";
    return NULL;
}

static const QfNode *resolve(const Context *c, const X *x)
{
    QfNode *base=node_at(c->root,c->use->prefix.v,c->use->prefix.n);
    for (size_t i=0; base && i<c->use->rec->tags.n; i++) {
        const TagPath *tag=&c->use->rec->tags.v[i];
        if (tag->name==x->u.name) return node_at(base,tag->path.v,tag->path.n);
    }
    return NULL;
}

static bool emit(Context *c, char op, uint32_t value)
{
    if (c->size==WORD_OPS) { c->error="source expression too long"; return false; }
    c->program[c->size++]=(QiInstruction){op,value};
    return true;
}

static bool lower(Context *c, const X *x, QiPolynomial *out, unsigned depth)
{
    if (depth>WORD_DEPTH) { c->error="expression depth exceeded"; return false; }
    if (x->k==X_NUM) {
        if (x->u.num.frac || x->u.num.unit) {
            c->error="expected a bare integer, no physical units or decimals";
            return false;
        }
        uint32_t v=(uint32_t)x->u.num.mant;
        return emit(c,'c',v) && add(out,0,v);
    }
    if (x->k==X_TAG) {
        const QfNode *v=resolve(c,x);
        if (!v) { c->error="unresolved reference"; return false; }
        for (unsigned i=0; i<VARS; i++) if (c->role[i]==v) {
            c->reads|=1u<<i;
            return emit(c,'v',i) && add(out,var(i),1);
        }
        if (literal(c,v)) return emit(c,'c',(uint32_t)v->lo) && add(out,0,(uint32_t)v->lo);
        c->error="expected a fixed %count parameter, tap or command";
        return false;
    }
    if (x->k!=X_ARITH || (x->u.ar.op!='+' && x->u.ar.op!='-' && x->u.ar.op!='*')) {
        c->error="unsupported word operator";
        return false;
    }
    QiPolynomial a={0},b={0};
    return lower(c,x->u.ar.a,&a,depth+1) && lower(c,x->u.ar.b,&b,depth+1) &&
           emit(c,x->u.ar.op,0) && combine(out,&a,&b,x->u.ar.op);
}

static const char *isolate(QIr *ir, Context *c, QiWord *l)
{
    QiPolynomial a={0},b={0},diff={0};
    if (!lower(c,c->eq->u.ar.a,&a,0) || !lower(c,c->eq->u.ar.b,&b,0) ||
        !emit(c,'-',0) || !combine(&diff,&a,&b,'-'))
        return c->error ? c->error : "polynomial budget exceeded";
    l->reads=c->reads&((1u<<QX_TAPS)-1);
    uint32_t scale=0;
    for (unsigned i=0; i<diff.n; i++) {
        QiTerm m=diff.v[i];
        if (m.powers==var(NEXT)) scale=m.coefficient;
        else if (degree(m.powers,NEXT)) return "implicit output";
        else if (!add(&l->step,m.powers,m.coefficient)) return "polynomial budget exceeded";
    }
    if (scale!=1 && scale!=UINT32_MAX) return "output requires coefficient +1 or -1";
    if (scale==1) for (unsigned i=0; i<l->step.n; i++)
        l->step.v[i].coefficient=0u-l->step.v[i].coefficient;
    l->length=c->size;
    size_t bytes=sizeof *l->source*l->length;
    l->source=memcpy(qf_alloc_raw(ir->mem,bytes),c->program,bytes);
    Buf text={0};
    qf_print(&text,c->eq);
    l->equation=qi_keep_string(ir,text.s);
    qf_buf_free(&text);
    return NULL;
}

/* A state-independent output modulo two gives the first bit. For
 * differences divisible by 2^k, k>=1, higher order terms vanish modulo
 * 2^(k+1). Even partial derivatives then give each successive bit. */
static bool gains_bit(QiWord *l)
{
    uint32_t v[NEXT]={0};
    unsigned parity[2]={0};
    for (unsigned mask=0; mask<(1u<<NEXT); mask++) {
        for (unsigned i=0; i<NEXT; i++) v[i]=mask>>i&1;
        unsigned b=qx_evaluate(&l->step,v,-1)&1;
        if (!(mask&((1u<<QX_TAPS)-1))) parity[v[DRIVE]]=b;
        if (b!=parity[v[DRIVE]]) return false;
    }
    /* If the image has one parity even across all drives, that
     * parity is an invariant of every site from step one onward. */
    bool restricted=false;
    for (unsigned mask=0; mask<(1u<<NEXT); mask++) {
        for (unsigned i=0; i<NEXT; i++) v[i]=mask>>i&1;
        bool reachable=true;
        if (parity[0]==parity[1])
            for (unsigned j=0; j<QX_TAPS; j++) if (v[j]!=parity[0]) reachable=false;
        for (unsigned i=0; i<QX_TAPS; i++) if ((l->deps>>i&1) && (qx_evaluate(&l->step,v,i)&1)) {
            if (reachable) return false;
            restricted=true;
        }
    }
    l->invariant=restricted;
    return true;
}

static unsigned low_equal(uint32_t x)
{
    unsigned k=0;
    while (k<32 && !(x>>k&1)) k++;
    return k;
}

/* A single dependency follows one predecessor at every step. Compare
 * pairs with given residues modulo four. For a polynomial P, the
 * divided difference (P(x)-P(y))/(x-y) is itself a polynomial, with
 * the derivative on the diagonal. Its first two bits depend only on
 * these residues and the drive modulo four. */
unsigned qx_scalar_bound(const QiWord *l,unsigned width)
{
    if (width<2 || width>32 || !l->deps || (l->deps&(l->deps-1))) return 0;
    unsigned tap=0;
    while (!(l->deps>>tap&1)) tap++;
    unsigned gain[16][4], post[16][4], min[16];
    for (unsigned i=0;i<16;i++) {
        unsigned x=i/4,y=i%4;
        min[i]=x==y ? 2:low_equal(x-y);
        for (unsigned u=0;u<4;u++) {
            uint32_t v[NEXT]={0};
            v[DRIVE]=u;
            v[tap]=x;
            uint32_t a=qx_evaluate(&l->step,v,-1);
            v[tap]=y;
            uint32_t b=qx_evaluate(&l->step,v,-1);
            unsigned bits=x==y ? low_equal(qx_evaluate(&l->step,v,tap)):low_equal(a-b)-min[i];
            gain[i][u]=bits<2 ? bits:2;
            post[i][u]=4*(a&3)+(b&3);
        }
    }
    for (unsigned t=1;t<2*width;t++) {
        unsigned next[16];
        for (unsigned i=0;i<16;i++) next[i]=width;
        bool any=false;
        for (unsigned i=0;i<16;i++) for (unsigned u=0;u<4;u++) {
            unsigned j=post[i][u], k=min[i]+gain[i][u];
            if (k<next[j]) { next[j]=k; any=true; }
        }
        if (!any) return t;
        if (!memcmp(min,next,sizeof min)) return 0;
        memcpy(min,next,sizeof min);
    }
    /* Either some common drive permutes parities or a cycle of odd
     * derivatives preserves a difference in the top bit. Otherwise
     * every two steps after the first would gain at least one bit. */
    return 0;
}

/* Summing over a periodic ring identifies translated state monomials.
 * A linear total survives if every nonlinear orbit cancels. */
static void analyze(QiWord *l)
{
    QiPolynomial sums={0};
    unsigned gain=32;
    bool supported=true;
    for (unsigned i=0; i<l->step.n; i++) {
        QiTerm m=l->step.v[i];
        if (!m.powers) { l->sum_bias=m.coefficient; continue; }
        if (m.powers==var(DRIVE)) { l->sum_drive=m.coefficient; continue; }
        if (degree(m.powers,DRIVE)) supported=false;
        unsigned first=QX_TAPS;
        for (unsigned j=0; j<QX_TAPS; j++) if (degree(m.powers,j)) {
            if (first==QX_TAPS) first=j;
            unsigned d=j>QX_RADIUS ? j-QX_RADIUS : QX_RADIUS-j;
            if (d>l->radius) l->radius=d;
            l->deps|=1u<<j;
        }
        if (first==QX_TAPS) continue;
        unsigned bits=0;
        while (!(m.coefficient>>bits&1)) bits++;
        if (bits<gain) gain=bits;
        if (!degree(m.powers,DRIVE) && !add(&sums,m.powers>>(4*first),m.coefficient)) supported=false;
    }
    for (unsigned i=0; i<sums.n; i++) {
        if (sums.v[i].powers!=1) supported=false;
        else l->sum_scale=sums.v[i].coefficient;
    }
    l->closed=supported;
    if (!gain && gains_bit(l)) { gain=1; l->parity=true; }
    l->gain=gain;
    if (gain) l->bound=(32+gain-1)/gain;
    if (l->deps && !(l->deps&(l->deps-1))) {
        unsigned scalar=qx_scalar_bound(l,32);
        if (scalar && (!l->bound || scalar<l->bound)) l->bound=scalar;
        if (!l->bound) l->recovery=QX_PERSISTENT;
    }
    if (l->bound) l->recovery=l->bound<=l->history ? QX_SUFFICIENT : QX_SHORT;
}

bool qi_compile_word(Front *f, QIr *ir, const InstInfo **order)
{
    for (size_t i=0; i<f->insts.n; i++) {
        const InstInfo *in=order[i];
        if (!qi_has_role(f,in,"quad.#WordPlan")) continue;
        QiWord *l=qf_alloc(ir->mem,sizeof *l);
        l->law=qi_string(f,ir,in->node,"law");
        l->name=qi_keep_string(ir,in->name);
        if (ir->word || !l->law || !qi_structural(f,in) ||
            !qi_count(f,in->node,"sites",3,1<<20,0,&l->sites) ||
            !qi_count(f,in->node,"history",0,QX_HISTORY,0,&l->history) ||
            !qi_count(f,in->node,"seed",0,UINT32_MAX,0,&l->seed)) {
            qf_diag(f,true,in->decls.v[0]->loc,"%s: expected one word plan, 3..1048576 sites, unsigned seed and 0..64 history",in->name);
            return false;
        }
        l->width=32;
        l->wrapping=l->periodic=l->previous_taps=l->current_drive=true;
        unsigned j=0;
        while (j<f->insts.n && strcmp(l->law,order[j]->name)) j++;
        Context c;
        const char *why=bind(&c,f,j==f->insts.n ? NULL : order[j]);
        if (!why) why=isolate(ir,&c,l);
        qf_records_free(&c.uses);
        if (why) {
            qf_diag(f,true,in->decls.v[0]->loc,"%s: cannot compile word law %s: %s",in->name,l->law,why);
            return false;
        }
        analyze(l);
        ir->word=l;
    }
    return true;
}

void qi_word_text(Buf *out, const QIr *ir)
{
    const QiWord *l=ir->word;
    if (!l) return;
    qf_buf_printf(out,"word32 %s law=%s sites=%u seed=%u width=%u wrapping=unsigned periodic previous=",
                  l->name,l->law,l->sites,l->seed,l->width);
    for (int i=0; i<QX_TAPS; i++) if (l->reads&(1u<<i)) qf_buf_printf(out,"%+d ",i-QX_RADIUS);
    qf_buf_printf(out,"drive=current a*(i+1)+b history=%u\n  equation %s\n",l->history,l->equation);
    qf_buf_puts(out,"  offsets=");
    for (int i=0; i<QX_TAPS; i++) if (l->deps&(1u<<i)) qf_buf_printf(out,"%+d ",i-QX_RADIUS);
    const char *proof=l->bound ? "sufficient" : l->recovery==QX_PERSISTENT ? "persistent" : "unknown";
    qf_buf_printf(out,"sum=%s proof=%s bound=%u budget=%u replay=%s\n",l->closed ? "closed" : "scan",proof,
                  l->bound,l->history,l->recovery==QX_SUFFICIENT ? "eligible" :
                  l->recovery==QX_SHORT ? "insufficient history" : "refused");
}
