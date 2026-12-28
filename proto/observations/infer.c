#include "infer.h"

/* Each variable has one four-bit exponent. Refuse an expansion before
 * exponent overflow or loss of a term. Coefficients wrap by definition. */
static unsigned degree(uint32_t powers, unsigned j) { return (powers>>(4*j))&15; }
static uint32_t var(unsigned i) { return 1u<<(4*i); }

static bool add(Polynomial *p, uint32_t powers, uint32_t c)
{
    if (!c) return true;
    unsigned i=0;
    while (i<p->n && p->v[i].powers!=powers) i++;
    if (i==p->n) {
        if (p->n==TERMS) return false;
        p->v[p->n++]=(Monomial){powers,c};
    } else if (!(p->v[i].coefficient+=c)) p->v[i]=p->v[--p->n];
    return true;
}

static bool combine(Polynomial *p, const Polynomial *a, const Polynomial *b, int op)
{
    if (op=='+' || op=='-') {
        *p=*a;
        for (unsigned i=0; i<b->n; i++) {
            Monomial m=b->v[i];
            if (!add(p,m.powers,op=='+' ? m.coefficient : 0u-m.coefficient)) return false;
        }
        return true;
    }
    if (op!='*') return false;
    for (unsigned i=0; i<a->n; i++) for (unsigned j=0; j<b->n; j++) {
        Monomial x=a->v[i], y=b->v[j];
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
} Context;

static const QfNode *field(Front *f, const QfNode *n, const char *label)
{
    uint32_t id=feat_lookup(f,qf_sym(f,label));
    return id==QF_BOTTOM ? NULL : node_arc(n,id);
}

static bool word(const Context *c, const QfNode *v)
{
    return v && v->type==c->count && (v->flags&NF_VALUE) && v->lo==Q_NINF && v->hi==Q_INF;
}

static bool literal(const Context *c, const QfNode *v)
{
    return v && v->type==c->count && (v->flags&NF_VALUE) && v->lo==v->hi &&
           v->lo>Q_NINF && v->hi<Q_INF;
}

static const char *bind(Context *c, Front *f, const char *name)
{
    *c=(Context){.count=type_lookup(f,qf_sym(f,"%count"))};
    uint32_t id=qf_instance(f,name), profile=type_lookup(f,qf_sym(f,"#Word32"));
    uint32_t tap=type_lookup(f,qf_sym(f,"#Tap"));
    if (id==QF_BOTTOM || profile==QF_BOTTOM || tap==QF_BOTTOM) return "missing profile";
    InstInfo *in=&f->insts.v[id];
    c->root=in->node;
    if (!is_subtype(f,c->root->type,profile)) return "wrong profile";
    c->role[NEXT]=field(f,c->root,"next");
    c->role[DRIVE]=field(f,c->root,"drive");
    for (unsigned i=0; i<c->root->narcs; i++) {
        const QfNode *obj=c->root->arcs[i].val;
        if (!is_subtype(f,obj->type,tap)) continue;
        const QfNode *off=field(f,obj,"offset"), *v=field(f,obj,"value");
        if (!literal(c,off) || off->lo < -RADIUS || off->lo>RADIUS) return "unknown or distant tap";
        unsigned k=(unsigned)(RADIUS+off->lo);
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

static bool lower(Context *c, const X *x, Polynomial *out, unsigned depth)
{
    if (depth>48) { c->error="expression budget"; return false; }
    if (x->k==X_NUM && !x->u.num.frac && !x->u.num.unit)
        return add(out,0,(uint32_t)x->u.num.mant);
    if (x->k==X_TAG) {
        const QfNode *v=resolve(c,x);
        if (!v) { c->error="unresolved reference"; return false; }
        for (unsigned i=0; i<VARS; i++) if (c->role[i]==v) {
            c->reads|=1u<<i;
            return add(out,var(i),1);
        }
        if (literal(c,v)) return add(out,0,(uint32_t)v->lo);
        c->error="unbound parameter or input";
        return false;
    }
    if (x->k!=X_ARITH || x->u.ar.op=='/') { c->error="unsupported operator"; return false; }
    Polynomial a={0},b={0};
    return lower(c,x->u.ar.a,&a,depth+1) && lower(c,x->u.ar.b,&b,depth+1)
        && combine(out,&a,&b,x->u.ar.op);
}

static uint32_t evaluate(const Polynomial *p, const uint32_t *v, int derivative)
{
    uint32_t sum=0;
    for (unsigned i=0; i<p->n; i++) {
        Monomial m=p->v[i];
        uint32_t value=m.coefficient;
        for (int j=0; j<NEXT; j++) {
            unsigned e=degree(m.powers,j);
            if (j==derivative) {
                value*=e;
                if (e) e--;
            }
            for (unsigned k=0; k<e; k++) value*=v[j];
        }
        sum+=value;
    }
    return sum;
}

/* A state-independent output modulo two gives the first bit. For
 * differences divisible by 2^k, k>=1, higher order terms vanish modulo
 * 2^(k+1). Even partial derivatives then give each successive bit. */
static bool gains_bit(Law *l)
{
    uint32_t v[NEXT]={0};
    unsigned parity[2]={0};
    for (unsigned mask=0; mask<(1u<<NEXT); mask++) {
        for (unsigned i=0; i<NEXT; i++) v[i]=mask>>i&1;
        unsigned b=evaluate(&l->step,v,-1)&1;
        if (!(mask&((1u<<TAPS)-1))) parity[v[DRIVE]]=b;
        if (b!=parity[v[DRIVE]]) return false;
    }
    /* If the image has one parity even across all drives, that
     * parity is an invariant of every site from step one onward. */
    bool restricted=false;
    for (unsigned mask=0; mask<(1u<<NEXT); mask++) {
        for (unsigned i=0; i<NEXT; i++) v[i]=mask>>i&1;
        bool reachable=true;
        if (parity[0]==parity[1])
            for (unsigned j=0; j<TAPS; j++) if (v[j]!=parity[0]) reachable=false;
        for (unsigned i=0; i<TAPS; i++) if ((l->deps>>i&1) && (evaluate(&l->step,v,i)&1)) {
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
static unsigned scalar_bound(const Law *l,unsigned width)
{
    CHECK(width>=2 && width<=32 && l->deps && !(l->deps&(l->deps-1)));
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
            uint32_t a=evaluate(&l->step,v,-1);
            v[tap]=y;
            uint32_t b=evaluate(&l->step,v,-1);
            unsigned bits=x==y ? low_equal(evaluate(&l->step,v,tap)):low_equal(a-b)-min[i];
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
    /* If a parity permutation or a cycle of odd derivatives exists,
     * two seeds disagree forever. Otherwise every two steps after the
     * first gain a bit. See PRECISION.md. */
    return 0;
}

/* Summing over a periodic ring identifies translated state monomials.
 * A linear total survives if every nonlinear orbit cancels. */
static void analyze(Law *l)
{
    Polynomial sums={0};
    unsigned gain=32;
    bool supported=true;
    for (unsigned i=0; i<l->step.n; i++) {
        Monomial m=l->step.v[i];
        if (!m.powers) { l->sum_bias=m.coefficient; continue; }
        if (m.powers==var(DRIVE)) { l->sum_drive=m.coefficient; continue; }
        if (degree(m.powers,DRIVE)) supported=false;
        unsigned first=TAPS;
        for (unsigned j=0; j<TAPS; j++) if (degree(m.powers,j)) {
            if (first==TAPS) first=j;
            unsigned d=j>RADIUS ? j-RADIUS : RADIUS-j;
            if (d>l->radius) l->radius=d;
            l->deps|=1u<<j;
        }
        if (first==TAPS) continue;
        unsigned bits=0;
        while (!(m.coefficient>>bits&1)) bits++;
        if (bits<gain) gain=bits;
        if (!degree(m.powers,DRIVE)) CHECK(add(&sums,m.powers>>(4*first),m.coefficient));
    }
    for (unsigned i=0; i<sums.n; i++) {
        if (sums.v[i].powers!=1) supported=false;
        else l->sum_scale=sums.v[i].coefficient;
    }
    l->closed=supported;
    if (!gain && gains_bit(l)) { gain=1; l->parity=true; }
    l->gain=gain;
    l->horizon=gain ? (32+gain-1)/gain : 0;

    if (l->deps && !(l->deps&(l->deps-1))) {
        l->scalar=true;
        l->bound=scalar_bound(l,32);
        CHECK(!l->horizon || l->bound);
        if (l->horizon && l->horizon<l->bound) l->bound=l->horizon;
        if (l->bound && l->bound<=H && (!l->horizon || l->bound<l->horizon)) {
            l->path=true;
            l->horizon=l->bound;
        }
    }

    /* The old fast kernel is legal only on exact coefficient identity. */
    Polynomial diff=l->step;
    unsigned x=var(RADIUS);
    l->specialized=add(&diff,x,0u-2) && add(&diff,x+var(RADIUS-1),0u-2) &&
        add(&diff,x+var(RADIUS+1),2) && add(&diff,var(DRIVE),0u-1) && !diff.n;
}

Law infer(Front *f, const char *name)
{
    Law l={.name=name};
    Context c;
    l.error=bind(&c,f,name);
    if (!l.error) {
        Polynomial a={0},b={0},diff={0};
        if (!lower(&c,c.eq->u.ar.a,&a,0) || !lower(&c,c.eq->u.ar.b,&b,0) ||
            !combine(&diff,&a,&b,'-')) l.error=c.error ? c.error : "polynomial budget";
        l.reads=c.reads & ((1u<<TAPS)-1);
        uint32_t scale=0;
        for (unsigned i=0; !l.error && i<diff.n; i++) {
            Monomial m=diff.v[i];
            if (m.powers==var(NEXT)) scale=m.coefficient;
            else if (degree(m.powers,NEXT)) l.error="implicit output";
            else CHECK(add(&l.step,m.powers,m.coefficient));
        }
        if (!l.error && scale!=1 && scale!=UINT32_MAX) l.error="output not isolated with unit sign";
        if (!l.error) {
            if (scale==1) for (unsigned i=0; i<l.step.n; i++)
                l.step.v[i].coefficient=0u-l.step.v[i].coefficient;
            analyze(&l);
        }
    }
    qf_records_free(&c.uses);
    return l;
}

uint32_t law_eval(const Law *l, const uint32_t *x, unsigned n, unsigned i, Input u)
{
    uint32_t v[NEXT]={0};
    for (unsigned j=0; j<TAPS; j++) if (l->deps>>j&1)
        v[j]=x[(n+i+j-RADIUS)%n];
    v[DRIVE]=u.a*(i+1)+u.b;
    return evaluate(&l->step,v,-1);
}

/* Independent evaluator of the resolved equality. No normalization,
 * dependency mask, recovery bound or numerical specialization. */
static uint32_t raw(const Context *c, const X *x, const uint32_t *v)
{
    if (x->k==X_NUM) return (uint32_t)x->u.num.mant;
    if (x->k==X_TAG) {
        const QfNode *node=resolve(c,x);
        for (unsigned j=0; j<VARS; j++) if (node && c->role[j]==node) return v[j];
        CHECK(literal(c,node));
        return (uint32_t)node->lo;
    }
    CHECK(x->k==X_ARITH);
    uint32_t a=raw(c,x->u.ar.a,v), b=raw(c,x->u.ar.b,v);
    if (x->u.ar.op=='+') return a+b;
    if (x->u.ar.op=='-') return a-b;
    CHECK(x->u.ar.op=='*');
    return a*b;
}

static uint32_t residual(const Context *c, const uint32_t *v)
{
    return raw(c,c->eq->u.ar.a,v)-raw(c,c->eq->u.ar.b,v);
}

void law_reference(Front *f, const Law *l, Oracle *o, unsigned n, Input u)
{
    Context c;
    CHECK(!bind(&c,f,l->name));
    uint32_t sum=0, out=0, drive=0;
    for (unsigned i=0; i<n; i++) {
        uint32_t v[VARS]={0};
        for (unsigned j=0; j<TAPS; j++) v[j]=o->x[(i+n+j-RADIUS)%n];
        v[DRIVE]=u.a*(i+1)+u.b;
        uint32_t a=residual(&c,v);
        v[NEXT]=1;
        uint32_t slope=residual(&c,v)-a;
        CHECK(slope==1 || slope==UINT32_MAX);
        v[NEXT]=slope==1 ? 0u-a : a;
        CHECK(!residual(&c,v));
        o->y[i]=v[NEXT];
        sum+=o->x[i];
        out+=o->y[i];
        drive+=v[DRIVE];
    }
    if (l->closed) CHECK(out==l->sum_scale*sum+l->sum_drive*drive+n*l->sum_bias);
    qf_records_free(&c.uses);
    uint32_t *old=o->x;
    o->x=o->y;
    o->y=old;
}

uint32_t law_at(const Law *l,const uint32_t values[TAPS],uint32_t drive)
{
    uint32_t v[NEXT];
    memcpy(v,values,TAPS*sizeof *values);
    v[DRIVE]=drive;
    return evaluate(&l->step,v,-1);
}

#ifndef Q_PLAN_ONLY
/* Independent two-bit semantics. Enumerate the relation before projecting
 * away next. In a three-site periodic world all pairs initially disagreeing
 * may follow the same commands. Keep distinct reachable pairs only. */
enum { WORDS=4, STATES=64, CONTROLS=16, ROWS=4096 };

static unsigned horizon(const uint8_t *table)
{
    uint8_t transitions[STATES][CONTROLS];
    for (unsigned s=0; s<STATES; s++) for (unsigned cmd=0; cmd<CONTROLS; cmd++) {
        unsigned next=0;
        for (unsigned i=0; i<3; i++) {
            unsigned idx=0;
            for (unsigned j=0; j<TAPS; j++) {
                unsigned site=(i+3+j-RADIUS)%3;
                idx|=((s>>(2*site))&3)<<(2*j);
            }
            idx|=(((cmd/4)*(i+1)+cmd%4)&3)<<(2*DRIVE);
            next|=(unsigned)table[idx]<<(2*i);
        }
        transitions[s][cmd]=(uint8_t)next;
    }
    uint64_t pairs[STATES], next[STATES];
    for (unsigned i=0; i<STATES; i++) pairs[i]=~(UINT64_C(1)<<i);
    for (unsigned h=1;; h++) {
        memset(next,0,sizeof next);
        bool any=false;
        for (unsigned i=0; i<STATES; i++) for (unsigned j=0; j<STATES; j++) {
            if (!(pairs[i] & (UINT64_C(1)<<j))) continue;
            for (unsigned u=0; u<CONTROLS; u++) {
                unsigned a=transitions[i][u], b=transitions[j][u];
                if (a==b) continue;
                next[a]|=UINT64_C(1)<<b;
                any=true;
            }
        }
        if (!any) return h;
        if (!memcmp(next,pairs,sizeof pairs)) return 0;
        for (unsigned i=0; i<STATES; i++) CHECK(!(next[i]&~pairs[i]));
        memcpy(pairs,next,sizeof pairs);
    }
}

static unsigned small_check(Front *f, const Law *l)
{
    Context c;
    CHECK(!bind(&c,f,l->name));
    uint8_t table[ROWS];
    for (unsigned row=0; row<ROWS; row++) {
        uint32_t v[VARS];
        for (unsigned i=0; i<NEXT; i++) v[i]=(row>>(2*i))&3;
        unsigned solutions=0;
        for (unsigned b=0; b<WORDS; b++) {
            v[NEXT]=b;
            if (!(residual(&c,v)&3)) { table[row]=b; solutions++; }
        }
        CHECK(solutions==1 && table[row]==(evaluate(&l->step,v,-1)&3));
    }
    unsigned support=0;
    for (unsigned j=0; j<TAPS; j++) for (unsigned row=0; row<ROWS; row++) {
        if (table[row]!=table[row&~(3u<<(2*j))]) support|=1u<<j;
    }
    CHECK(!(support&~l->deps));
    unsigned h=horizon(table);
    if (l->gain) CHECK(h && h<=(2+l->gain-1)/l->gain);
    if (l->scalar) CHECK(scalar_bound(l,2)==h && !!l->bound==!!h);
    qf_records_free(&c.uses);
    return h;
}

/* An independent exact comparison on all two-bit scalar states.
 * An edge means an old disagreement can survive a common command. */
static unsigned scalar_horizon(uint32_t a,uint32_t b,uint32_t c,uint32_t d,uint32_t control)
{
    unsigned pairs=0;
    for (unsigned i=0; i<4; i++) for (unsigned j=0; j<4; j++)
        if (i!=j) pairs|=1u<<(4*i+j);
    for (unsigned h=1;; h++) {
        unsigned after=0;
        for (unsigned u=0; u<4; u++) {
            unsigned y[4];
            for (unsigned x=0; x<4; x++) y[x]=(a*x*x*x+b*x*x+c*x+d+control*u)&3;
            for (unsigned i=0; i<4; i++) for (unsigned j=0; j<4; j++)
                if ((pairs>>(4*i+j)&1) && y[i]!=y[j]) after|=1u<<(4*y[i]+y[j]);
        }
        if (!after) return h;
        if (after==pairs) return 0;
        CHECK(!(after&~pairs));
        pairs=after;
    }
}

static void cubic_sweep(void)
{
    Buf src={0};
    for (unsigned i=0; i<512; i++)
        qf_buf_printf(&src,"case%u: #Cubic & {a:%u,b:%u,c:%u,d:%u,control:%u}\n",
                      i,i&3,i>>2&3,i>>4&3,i>>6&3,i>>8);
    Front *f=load_source("proto/observations/laws.quad",src.s);
    qf_buf_free(&src);
    unsigned coeff=0, parity=0, invariant=0, persistent=0;
    for (unsigned i=0; i<512; i++) {
        char name[32];
        snprintf(name,sizeof name,"case%u",i);
        Law l=infer(f,name);
        CHECK(!l.error);
        unsigned a=i&3, b=i>>2&3, c=i>>4&3, d=i>>6&3, control=i>>8;
        unsigned h=scalar_horizon(a,b,c,d,control);
        CHECK(!!h==!!l.horizon);
        if (!h) persistent++;
        else if (l.invariant) invariant++;
        else if (l.parity) parity++;
        else coeff++;
        for (uint32_t x=0; x<4; x++) for (uint32_t u=0; u<4; u++) {
            uint32_t row[3]={0,x,0};
            CHECK(law_eval(&l,row,3,1,(Input){0,u})==a*x*x*x+b*x*x+c*x+d+control*u);
        }
    }
    printf("Cubics 512: coefficient=%u parity=%u invariant=%u persistent=%u classification errors=0\n",
           coeff,parity,invariant,persistent);
    qf_free(f);
}

static uint32_t direct(unsigned code,uint32_t x,uint32_t u)
{
    uint32_t result=0;
    for (unsigned j=0;j<4;j++,code>>=2)
        result=result*x+(code&3)+u*((code>>8)&3);
    return result;
}

/* Independent reference for two or four bits. Keep only distinct
 * pairs, since the update is deterministic for a common input. */
static unsigned exact_small(unsigned code,unsigned width)
{
    unsigned n=1u<<width;
    CHECK(n<=16);
    uint8_t table[16][16];
    unsigned pairs[16]={0};
    for (unsigned x=0;x<n;x++) {
        pairs[x]=((1u<<n)-1)^(1u<<x);
        for (unsigned u=0;u<n;u++) table[x][u]=direct(code,x,u)&(n-1);
    }
    for (unsigned t=1;;t++) {
        unsigned next[16]={0};
        bool any=false;
        for (unsigned x=0;x<n;x++) for (unsigned y=0;y<n;y++)
            if (pairs[x]&(1u<<y)) for (unsigned u=0;u<n;u++) {
                unsigned a=table[x][u], b=table[y][u];
                if (a!=b) { next[a]|=1u<<b; any=true; }
            }
        if (!any) return t;
        if (!memcmp(next,pairs,sizeof pairs)) return 0;
        memcpy(pairs,next,sizeof pairs);
    }
}

static void controlled_sweep(bool large)
{
    unsigned cases=large ? 65536:256, persistent=0, prior=0, extra=0, over=0, tight=0;
    for (unsigned start=0;start<cases;start+=256) {
        Buf src={0};
        for (unsigned k=start;k<start+256;k++) {
            unsigned code=large ? k:((k*40503u+91u)&65535);
            qf_buf_printf(&src,"trial%u: #Controlled & {",code);
            for (unsigned j=0;j<8;j++)
                qf_buf_printf(&src,"%c:%u,",'a'+j,(code>>(2*j))&3);
            qf_buf_puts(&src,"}\n");
        }
        Front *f=load_source("proto/observations/laws.quad",src.s);
        qf_buf_free(&src);
        for (unsigned k=start;k<start+256;k++) {
            unsigned code=large ? k:((k*40503u+91u)&65535);
            char name[32];
            snprintf(name,sizeof name,"trial%u",code);
            Law l=infer(f,name);
            CHECK(!l.error && !(l.deps&~(1u<<RADIUS)));
            unsigned h=exact_small(code,2);
            CHECK(!!h==!!(l.horizon || l.bound));
            if (l.deps) CHECK(h==scalar_bound(&l,2));
            if (!h) persistent++;
            else {
                unsigned h4=exact_small(code,4);
                unsigned cap=l.deps ? scalar_bound(&l,4):1;
                CHECK(h4 && h4<=cap && cap<=7);
                tight+=h4==cap;
                if (l.gain) prior++;
                else extra++;
                over+=l.bound>H;
            }
            uint32_t row[3]={0,code*2933197u,0}, u=code*125903u;
            CHECK(law_eval(&l,row,3,1,(Input){0,u})==direct(code,row[1],u));
        }
        qf_free(f);
    }
    if (large) CHECK(persistent==61952 && prior==2560 && extra==1024 && over==768 && tight==3536);
    printf("Controlled %u: persistent=%u prior=%u additional=%u over-cache=%u tight4=%u\n",
           cases,persistent,prior,extra,over,tight);
}

static void print_offsets(unsigned mask)
{
    putchar('{');
    bool comma=false;
    for (int i=0; i<TAPS; i++) if (mask>>i&1) {
        printf("%s%d",comma ? "," : "",i-RADIUS);
        comma=true;
    }
    putchar('}');
}

static void report(const Plan *plan, Front *f, const Law *l)
{
    unsigned h=small_check(f,l);
    printf("law=%s reads=",l->name);
    print_offsets(l->reads);
    printf(" deps=");
    print_offsets(l->deps);
    const char *proof="unknown";
    if (l->gain) proof=l->invariant ? "invariant":l->parity ? "parity":"coefficients";
    if (l->scalar && !l->bound) proof="persistent";
    if (l->bound>H) proof="over-capacity";
    if (l->path) proof="residues";
    printf(" radius=%u gain=%u horizon=%u sum=%s proof=%s small_h=%u\n",
           l->radius,l->gain,l->horizon,l->closed ? "yes":"unknown",proof,h);
    if (l->bound>H) printf("  certified=%u cache=%u\n",l->bound,H);
    if (l->closed)
        printf("  total_next = %u * total + %u * sum_drive + %u * sites (mod 2^32)\n",
               l->sum_scale,l->sum_drive,l->sum_bias);
    check_inferred(plan,f,l);
}

bool infer_one(const Plan *plan, const char *file, const char *name)
{
    Front *f=load_source(file,NULL);
    Law l=infer(f,name);
    if (l.error) fprintf(stderr,"Rejected %s (%s)\n",name,l.error);
    else report(plan,f,&l);
    qf_free(f);
    return !l.error;
}

/* A sound bound can be loose. These witnesses test the difference
 * between an inferred guarantee and the earliest valid replay. */
static void proof_limits(Front *f)
{
    Law z=infer(f,"zeroFunction"), e=infer(f,"eventual"), n=infer(f,"evenOnly");
    CHECK(z.horizon==2 && e.invariant && !n.horizon);
    uint32_t row[3]={0,3,0};
    for (unsigned i=1; i<=6; i++) {
        CHECK(!law_eval(&z,row,3,1,(Input){0}));
        row[1]=law_eval(&e,row,3,1,(Input){0});
        CHECK((row[1]==0)==(i==6));
    }
    for (unsigned b=0; b<=2; b+=2) {
        row[1]=b;
        CHECK(law_eval(&n,row,3,1,(Input){0})==b);
    }
    /* Compare the inferred path bound with the separate proof in
     * INFERENCE.md. The gain depends on both old and new parity. */
    Law g=infer(f,"gated");
    CHECK(!g.error && g.path && g.horizon==32 && small_check(f,&g)==2);
    for (unsigned x=0; x<4; x++) for (unsigned u=0; u<4; u++) {
        row[1]=x;
        uint32_t y=law_eval(&g,row,3,1,(Input){0,u});
        CHECK(y==(1u-u)*x*x*(x-1)+u);
        CHECK(!((y-u)&((1u<<(1+(u&1)))-1)));
        for (unsigned z=x+2; z<4; z+=2) {
            row[1]=z;
            uint32_t diff=y-law_eval(&g,row,3,1,(Input){0,u});
            unsigned bits=2-(x&1)+(u&1);
            CHECK(!(diff&((1u<<bits)-1)));
        }
    }
    Law alt=infer(f,"alternating");
    CHECK(alt.bound==63 && !alt.horizon);
    uint32_t x=0, y=1;
    for (unsigned t=1;t<=63;t++) {
        uint32_t u=(t-1)&1;
        row[1]=x;
        x=law_eval(&alt,row,3,1,(Input){0,u});
        row[1]=y;
        y=law_eval(&alt,row,3,1,(Input){0,u});
        CHECK(low_equal(x-y)==(t+1)/2);
    }
    /* In the ambiguous relation two distinct next values satisfy the
     * same input. The rejected implicit equation actually has one. */
    Context c;
    CHECK(!bind(&c,f,"ambiguous"));
    uint32_t v[VARS]={0};
    CHECK(residual(&c,v)==0);
    v[NEXT]=UINT32_C(1)<<31;
    CHECK(residual(&c,v)==0);
    qf_records_free(&c.uses);
    CHECK(!bind(&c,f,"implicit"));
    for (unsigned x=0; x<4; x++) {
        v[RADIUS]=x;
        for (unsigned y=0; y<4; y++) {
            v[NEXT]=y;
            CHECK((!(residual(&c,v)&3))==(y==0));
        }
    }
    qf_records_free(&c.uses);
}

void inference(const Plan *plan, Front *f)
{
    static const struct {
        const char *name;
        unsigned deps, steps;
        bool total;
    } cases[]={
        {"ring",14,32,true},{"reversed",14,32,true},{"fast",14,16,true},
        {"persistent",14,0,true},{"reset",0,1,true},{"cancel",4,11,true},
        {"aliased",0,1,true},{"wide",16,16,true},{"mixed",14,32,false},
        {"square",14,0,false},{"evenSquare",4,16,false},{"evenOnly",4,0,false},
        {"eventual",4,17,false},{"driven",4,16,false},
        {"interrupted",4,0,false},{"gated",4,32,false},{"zeroFunction",4,2,false},
        {"alternating",4,0,false},{"pair",17,16,true},{"leftOnly",2,32,true}
    };
    const char *invalid[]={"unbound","unplaced","ambiguous","inequality","quotient",
                           "simultaneous","noLaw","implicit","conflict"};
    for (size_t i=0; i<sizeof cases/sizeof *cases; i++) {
        Law l=infer(f,cases[i].name);
        CHECK(!l.error && l.deps==cases[i].deps && l.horizon==cases[i].steps);
        CHECK(l.closed==cases[i].total && l.specialized==(i<2));
        report(plan,f,&l);
    }
    for (size_t i=0; i<sizeof invalid/sizeof *invalid; i++) {
        Law l=infer(f,invalid[i]);
        CHECK(l.error);
        printf("Rejected %s (%s)\n",l.name,l.error);
    }
    proof_limits(f);
    cubic_sweep();
    controlled_sweep(getenv("QUAD_PRECISION_SWEEP")!=NULL);
}
#endif
