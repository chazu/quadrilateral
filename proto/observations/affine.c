#include "history.h"

/* A total affine Boolean relation. Free successor coordinates may be
 * correlated. One independent choice generates each direction in noise. */
enum { WIDTH=60, DRIVE=60, BIAS=61, SENSOR=60, QUERY=61, ROLES=62,
       LOCAL=10, MAX_CELLS=256 };
typedef struct { uint64_t v[WIDTH]; unsigned n; } Span;
typedef struct {
    unsigned n;
    uint64_t column[ROLES], reading, target;
    Span noise;
} Affine;
typedef struct { uint64_t in,out; } Equation;
static uint64_t bit(unsigned i) { return UINT64_C(1)<<i; }

static unsigned parity(uint64_t x)
{
    unsigned p=0;
    for (;x;x&=x-1) p^=1;
    return p;
}

/* A pivot is the lowest nonzero bit. Eliminate it before inserting. */
static uint64_t reduce(const Span *s,uint64_t x)
{
    for (unsigned i=0;i<s->n;i++) {
        uint64_t row=s->v[i];
        if (x&(row&-row)) x^=row;
    }
    return x;
}

static void insert(Span *s,uint64_t x)
{
    x=reduce(s,x);
    if (x) {
        CHECK(s->n<WIDTH);
        s->v[s->n++]=x;
    }
}

static bool role(const char *name,Equation *eq)
{
    if (!strcmp(name,"command")) eq->in=bit(DRIVE);
    else if (!strcmp(name,"reading")) eq->out=bit(SENSOR);
    else if (!strcmp(name,"target")) eq->out=bit(QUERY);
    else {
        if ((*name!='x' && *name!='y') || !name[1]) return false;
        unsigned i=0;
        for (const char *s=name+1;*s;s++) {
            if (*s<'0' || *s>'9') return false;
            i=10*i+(*s-'0');
            if (i>=WIDTH) return false;
        }
        if (*name=='x') eq->in=bit(i);
        else eq->out=bit(i);
    }
    return true;
}

static bool fits(const QiProp *p,const unsigned *slot,unsigned row)
{
    CHECK(p->cell[0]<MAX_CELLS && p->cell[1]<MAX_CELLS);
    CHECK(slot[p->cell[0]]<LOCAL && slot[p->cell[1]]<LOCAL);
    CHECK(p->cell[2]==QI_NONE || (p->cell[2]<MAX_CELLS && slot[p->cell[2]]<LOCAL));
    unsigned z=(row>>slot[p->cell[0]])&1, x=(row>>slot[p->cell[1]])&1;
    unsigned y=p->cell[2]==QI_NONE ? 0:(row>>slot[p->cell[2]])&1;
    switch (p->op) {
    case QI_EQUAL: return z==x;
    case QI_NOT: return z!=x;
    case QI_AND: return z==(x&y);
    case QI_OR: return z==(x|y);
    default: return false;
    }
}

/* Recognize one affine constraint after projecting out the law's private
 * temporaries. Check the entire local relation, including rejected rows. */
static bool local(const QIr *ir,unsigned first,const Equation *roles,Equation *eq)
{
    unsigned slot[MAX_CELLS], ids[LOCAL], n=0, external=0;
    for (unsigned i=0;i<MAX_CELLS;i++) slot[i]=QI_NONE;
    const char *name=ir->props[first].name;
    for (unsigned i=0;i<ir->nprops;i++) {
        const QiProp *p=&ir->props[i];
        if (strcmp(p->name,name)) continue;
        if (p->model!=QI_NONE || p->oneway || p->cover) return false;
        for (unsigned j=0;j<3;j++) {
            unsigned id=p->cell[j];
            if (id==QI_NONE || slot[id]!=QI_NONE) continue;
            if (n==LOCAL) return false;
            ids[n]=id;
            slot[id]=n;
            if (!ir->cells[id].inner) external|=1u<<n;
            n++;
        }
    }
    /* A shared temporary would make local existential projection unsafe. */
    for (unsigned i=0;i<ir->nprops;i++) if (strcmp(ir->props[i].name,name))
        for (unsigned j=0;j<3;j++) {
            unsigned id=ir->props[i].cell[j];
            if (id!=QI_NONE && slot[id]!=QI_NONE && ir->cells[id].inner) return false;
        }
    bool admitted[1<<LOCAL]={0};
    for (unsigned row=0;row<(1u<<n);row++) {
        bool ok=true;
        for (unsigned i=first;i<ir->nprops;i++)
            if (!strcmp(ir->props[i].name,name) && !fits(&ir->props[i],slot,row)) {
                ok=false;
                break;
            }
        if (ok) admitted[row&external]=true;
    }
    unsigned terms=0;
    for (unsigned j=0;j<n;j++) if ((external&(1u<<j)) && admitted[0]!=admitted[1u<<j]) {
        terms|=1u<<j;
        eq->in^=roles[ids[j]].in;
        eq->out^=roles[ids[j]].out;
    }
    if (!admitted[0]) eq->in^=bit(BIAS);
    for (unsigned row=0;row<(1u<<n);row++)
        if (admitted[row&external]!=(admitted[0]^parity(row&terms))) return false;
    return true;
}

static void add(Equation *a,Equation b)
{
    a->in^=b.in;
    a->out^=b.out;
}

static bool lower(const QIr *ir,Affine *a)
{
    if (ir->nphens!=1 || ir->ncells>MAX_CELLS || ir->nports || ir->nkernels ||
        ir->phens[0].nmodels || ir->naliases || ir->nops) return false;
    for (unsigned i=0;i<ir->nprops;i++) {
        const QiProp *p=&ir->props[i];
        bool binary=p->op==QI_AND || p->op==QI_OR;
        if (!binary && p->op!=QI_EQUAL && p->op!=QI_NOT) return false;
        if (p->cell[0]>=ir->ncells || p->cell[1]>=ir->ncells ||
            (binary ? p->cell[2]>=ir->ncells:p->cell[2]!=QI_NONE)) return false;
    }
    Equation roles[MAX_CELLS]={0}, pivot[ROLES]={0};
    uint64_t input=0,output=0;
    for (unsigned i=0;i<ir->ncells;i++) {
        const QiCell *c=&ir->cells[i];
        if (c->domain!=QI_SET || strcmp(ir->enums[c->kind].name,"bool") || c->mask!=3) return false;
        if (c->inner) continue;
        const char *path=strchr(c->path,'.');
        if (!path || !role(path+1,&roles[i])) return false;
        if ((roles[i].in&input) || (roles[i].out&output)) return false;
        input|=roles[i].in;
        output|=roles[i].out;
    }
    unsigned n=0;
    while (n<WIDTH && (input&bit(n))) n++;
    if (!n || input!=((bit(n)-1)|bit(DRIVE)) ||
        output!=((bit(n)-1)|bit(SENSOR)|bit(QUERY))) return false;
    *a=(Affine){.n=n};
    for (unsigned i=0;i<ir->nprops;i++) {
        unsigned j=0;
        while (j<i && strcmp(ir->props[j].name,ir->props[i].name)) j++;
        if (j<i) continue;
        Equation e={0};
        if (!local(ir,i,roles,&e)) return false;
        for (unsigned b=0;b<ROLES;b++) if ((e.out&bit(b)) && pivot[b].out) add(&e,pivot[b]);
        if (!e.out) {
            if (e.in) return false; /* Restriction on state or command. */
            continue;
        }
        unsigned b=0;
        while (!(e.out&bit(b))) b++;
        for (unsigned z=0;z<ROLES;z++) if (pivot[z].out&bit(b)) add(&pivot[z],e);
        pivot[b]=e;
    }
    for (unsigned b=SENSOR;b<=QUERY;b++)
        if (pivot[b].out!=bit(b) || (pivot[b].in&bit(DRIVE))) return false;
    a->reading=pivot[SENSOR].in;
    a->target=pivot[QUERY].in;
    for (unsigned i=0;i<n;i++) {
        if (pivot[i].out) {
            for (unsigned j=0;j<ROLES;j++) if (pivot[i].in&bit(j)) a->column[j]|=bit(i);
        } else {
            uint64_t direction=bit(i);
            for (unsigned j=0;j<n;j++) if (pivot[j].out&bit(i)) direction|=bit(j);
            insert(&a->noise,direction);
        }
    }
    return true;
}

static bool compile(const char *extra,Affine *a)
{
    Front *f=load_source("proto/observations/affine.quad",extra);
    QIr *ir=qf_elaborate(f,NULL);
    if (!ir) diagnostics(f);
    CHECK(ir);
    bool ok=lower(ir,a);
    qi_free(ir);
    qf_free(f);
    return ok;
}

enum { OMIT=2, NEVER=WIDTH+1 };
typedef struct { uint64_t point; Span diff; bool impossible; } Belief;

static Belief initial(unsigned n)
{
    Belief b={0};
    for (unsigned i=0;i<n;i++) insert(&b.diff,bit(i));
    return b;
}

static uint64_t image(const Affine *a,uint64_t x)
{
    uint64_t v=0;
    for (unsigned i=0;i<a->n;i++) if (x&bit(i)) v^=a->column[i];
    return v;
}

static void step(const Affine *a,Belief *b,unsigned command)
{
    if (b->impossible) return;
    b->point=image(a,b->point)^a->column[BIAS];
    Span next=a->noise;
    for (unsigned i=0;i<b->diff.n;i++) insert(&next,image(a,b->diff.v[i]));
    if (command==OMIT) insert(&next,a->column[DRIVE]);
    else if (command) b->point^=a->column[DRIVE];
    b->diff=next;
}

static unsigned read_bit(uint64_t form,uint64_t x)
{
    return parity(form&(x|bit(BIAS)));
}

static void observe(const Affine *a,Belief *b,unsigned value)
{
    if (b->impossible || value==OMIT) return;
    unsigned need=read_bit(a->reading,b->point)^value;
    uint64_t split=0;
    for (unsigned i=0;i<b->diff.n;i++)
        if (parity(a->reading&b->diff.v[i])) { split=b->diff.v[i]; break; }
    if (!split) {
        b->impossible=need;
        return;
    }
    if (need) b->point^=split;
    Span keep={0};
    for (unsigned i=0;i<b->diff.n;i++) {
        uint64_t v=b->diff.v[i];
        if (parity(a->reading&v)) v^=split;
        insert(&keep,v);
    }
    b->diff=keep;
}

static bool known(const Affine *a,const Belief *b,bool full)
{
    if (b->impossible) return false;
    if (full) return !b->diff.n;
    for (unsigned i=0;i<b->diff.n;i++)
        if (parity(a->target&b->diff.v[i])) return false;
    return true;
}

/* Follow one realizable record. For a fixed mask the space of possible
 * differences is independent of the values. Each iteration descends. */
static unsigned horizon(const Affine *a,bool drive,bool sensor,bool full)
{
    Belief b=initial(a->n);
    if (sensor) observe(a,&b,read_bit(a->reading,b.point));
    for (unsigned h=0;h<=a->n;h++) {
        if (known(a,&b,full)) return h;
        Span old=b.diff;
        step(a,&b,drive ? 0:OMIT);
        if (sensor) observe(a,&b,read_bit(a->reading,b.point));
        for (unsigned i=0;i<b.diff.n;i++) CHECK(!reduce(&old,b.diff.v[i]));
        if (old.n==b.diff.n) return NEVER;
    }
    CHECK(0);
    return NEVER;
}

static unsigned verify(const Affine *a,const Law *l,unsigned h,Belief b,unsigned set)
{
    unsigned count=0;
    for (unsigned o=0;o<=OMIT;o++) {
        Belief current=b;
        observe(a,&current,o);
        unsigned fine=0,answers=0;
        for (unsigned x=0;x<STATES;x++) {
            bool matches=(set&(1u<<x)) && (o==OMIT || o==l->reading[x]);
            CHECK(matches==(!current.impossible && !reduce(&current.diff,x^current.point)));
            if (matches) {
                fine|=1u<<x;
                answers|=1u<<((x>>1)&1);
            }
        }
        CHECK(current.impossible==!fine);
        CHECK(known(a,&current,true)==(fine && !(fine&(fine-1))));
        CHECK(known(a,&current,false)==(answers && !(answers&(answers-1))));
        if (known(a,&current,false)) CHECK(answers==(1u<<read_bit(a->target,current.point)));
        count++;
        if (!h) continue;
        for (unsigned u=0;u<=OMIT;u++) {
            unsigned next=0;
            for (unsigned x=0;x<STATES;x++) if (fine&(1u<<x))
                for (unsigned j=0;j<2;j++) if (u==OMIT || u==j) next|=l->post[x][j];
            Belief advanced=current;
            step(a,&advanced,u);
            count+=verify(a,l,h-1,advanced,next);
        }
    }
    return count;
}

static unsigned compare(const char *type,const Law *l)
{
    Affine a;
    char src[80];
    snprintf(src,sizeof src,"trial: #%s\n",type);
    CHECK(compile(src,&a) && a.n==3);
    for (unsigned x=0;x<STATES;x++) for (unsigned u=0;u<2;u++) {
        Belief b={.point=x};
        step(&a,&b,u);
        for (unsigned y=0;y<STATES;y++)
            CHECK(!reduce(&b.diff,y^b.point)==!!(l->post[x][u]&(1u<<y)));
    }
    return verify(&a,l,4,initial(3),255);
}

/* Couple a delay of m commands to a rotating block of m coordinates.
 * Only the first rotating coordinate is observed. */
static Affine coupled(unsigned m)
{
    Buf s={0};
    qf_buf_puts(&s,"#Chain: #Profile & {\n");
    for (unsigned i=0;i<2*m;i++) qf_buf_printf(&s,"x%u: bool, y%u: bool\n",i,i);
    for (unsigned i=0;i<2*m-1;i++) {
        if (i==m-1) qf_buf_printf(&s,"move%u: .y%u == .command\n",i,i);
        else qf_buf_printf(&s,"move%u: .y%u == .x%u\n",i,i,i+1);
    }
    qf_buf_printf(&s,"mix: .y%u == ((.x%u && !.x0) || (!.x%u && .x0))\n",2*m-1,m,m);
    qf_buf_printf(&s,"read: .reading == .x%u\nask: .target == .x0\n}\ntrial: #Chain\n",m);
    Affine a;
    CHECK(compile(s.s,&a) && a.n==2*m);
    qf_buf_free(&s);
    return a;
}

/* Compare symbolic horizons with explicit pairs for every two-bit affine
 * dynamics, linear sensor and linear target. A shared noise bit can enter
 * any subset of outputs. It is independent on the two paths. */
static unsigned pairs(unsigned code,unsigned noise,unsigned reading,unsigned target,
                      bool recorded,bool sensed)
{
    unsigned eligible=0,bad=0,edges[16]={0};
    for (unsigned p=0;p<16;p++) {
        unsigned x=p/4,y=p%4;
        if (sensed && parity((x^y)&reading)) continue;
        eligible|=1u<<p;
        if (target==4 ? x!=y:parity((x^y)&target)) bad|=1u<<p;
        for (unsigned u=0;u<2;u++) for (unsigned v=0;v<2;v++) {
            if (recorded && u!=v) continue;
            unsigned a=x+4*u+8,b=y+4*v+8;
            unsigned i=parity(a&code)+2*parity(a&(code>>4));
            unsigned j=parity(b&code)+2*parity(b&(code>>4));
            for (unsigned c=0;c<2;c++) for (unsigned d=0;d<2;d++)
                edges[p]|=1u<<(4*(i^(noise*c))+(j^(noise*d)));
        }
    }
    unsigned set=eligible;
    for (unsigned h=0;h<=16;h++) {
        if (!(set&bad)) return h;
        unsigned next=0;
        for (unsigned p=0;p<16;p++) if (set&(1u<<p)) next|=edges[p];
        next&=eligible;
        if (set==next) return NEVER;
        set=next;
    }
    CHECK(0);
    return NEVER;
}

static void family(void)
{
    unsigned checks=0, solved=0;
    for (unsigned code=0;code<256;code++) for (unsigned noise=0;noise<4;noise++) {
        Affine a={.n=2};
        const unsigned input[]={0,1,DRIVE,BIAS};
        for (unsigned j=0;j<4;j++) a.column[input[j]]=((code>>j)&1)+2*((code>>(j+4))&1);
        insert(&a.noise,noise);
        for (unsigned reading=0;reading<4;reading++) for (unsigned target=0;target<=4;target++) {
            a.reading=reading;
            a.target=target;
            for (unsigned m=0;m<4;m++) {
                unsigned h=horizon(&a,m&1,m&2,target==4);
                CHECK(h==pairs(code,noise,reading,target,m&1,m&2));
                checks++;
                solved+=h!=NEVER;
            }
        }
    }
    printf("Affine: %u/%u finite horizons in the two-bit family\n",solved,checks);
}

/* At the earliest horizon, erase each purchased field separately.
 * Give the observer every other field, including the early readings. */
static void necessity(const Affine *a,unsigned m,unsigned h)
{
    for (unsigned missing=1;missing<=h+m;missing++) {
        Belief b=initial(a->n);
        observe(a,&b,0);
        for (unsigned t=1;t<=h;t++) {
            step(a,&b,missing==t ? OMIT:0);
            if (missing<=h || t!=m+(missing-h-1)) observe(a,&b,0);
        }
        CHECK(!b.impossible && b.diff.n==1);
    }
}

static void scale(unsigned m)
{
    CHECK(m && m<=WIDTH/2);
    Affine a=coupled(m);
    unsigned h=horizon(&a,true,true,true);
    CHECK(horizon(&a,true,false,true)==NEVER && horizon(&a,false,true,true)==NEVER);
    CHECK(horizon(&a,true,false,false)==m && h==2*m-1);
    necessity(&a,m,h);
    uint64_t mask=bit(m)-1;
    unsigned checked=0;
    for (unsigned seed=0;seed<32;seed++) {
        uint64_t x=UINT64_C(131879)*(seed+3)&mask, y=UINT64_C(721899)*(seed+5)&mask;
        Belief b=initial(2*m);
        for (unsigned t=0;t<=2*h;t++) {
            if (t) {
                unsigned u=(t*3967+seed*4271)>>5&1;
                step(&a,&b,u);
                y=(y>>1)|(((x^y)&1)<<(m-1));
                x=(x>>1)|((uint64_t)u<<(m-1));
            }
            /* Ignore even the available early readings. */
            if (t>=m) observe(&a,&b,y&1);
            CHECK(!b.impossible && known(&a,&b,true)==(t>=h));
            CHECK(known(&a,&b,false)==(t>=m));
            if (t>=m) CHECK(read_bit(a.target,b.point)==(x&1));
            if (t>=h) { CHECK(b.point==(x|(y<<m))); checked++; }
        }
    }
    printf("Affine: %u state bits, target=%u full=%u checked=%u\n",2*m,m,h,checked);
}

void affine(const Law *mixed,const Law *shift,const Law *toggle,const Law *branch)
{
    Affine a;
    CHECK(!compile("trial: #Coupled",&a));
    CHECK(!compile("trial: #Partial",&a));
    CHECK(!compile("trial: #Invalid",&a));
    Law shared={.n=8};
    for (unsigned x=0;x<8;x++) {
        shared.reading[x]=x&1;
        for (unsigned u=0;u<2;u++) shared.post[x][u]=0x14u<<((x>>1)&1);
    }
    unsigned logs=compare("Shared",&shared);
    logs+=compare("Exchange",branch);
    logs+=compare("Toggle",toggle);
    logs+=compare("Mixed",mixed);
    logs+=compare("Shift",shift);
    printf("Affine: %u complete and partial logs, including inconsistent evidence\n",logs);
    family();
    for (unsigned m=1;m<=16;m*=2) scale(m);
    scale(30);
}

/* Generate all linear maps of two hidden inputs into three coordinates.
 * The old visible coordinate does not enter any equation. */
void switch_laws(unsigned law[64][4])
{
    const char *rhs[]={"(.x0 && !.x0)",".x0",".x1",
                       "((.x0 && !.x1) || (!.x0 && .x1))"};
    for (unsigned i=0;i<64;i++) {
        Buf b={0};
        qf_buf_puts(&b,"#Move: #Profile & {x0: bool,x1: bool,x2: bool,y0: bool,y1: bool,y2: bool\n"
                       "sense: .reading == .x2\nrequest: .target == .x0\n");
        for (unsigned j=0;j<3;j++)
            qf_buf_printf(&b,"move%u: .y%u == %s\n",j,j,rhs[((i>>j)&1)+2*((i>>(j+3))&1)]);
        qf_buf_puts(&b,"}\ntrial: #Move");
        Affine a;
        CHECK(compile(b.s,&a) && a.reading==4 && a.column[2]==0 && a.column[BIAS]==0 && !a.noise.n);
        for (unsigned x=0;x<4;x++) {
            law[i][x]=(unsigned)image(&a,x);
            CHECK(law[i][x]==(((x&1) ? i&7:0)^((x&2) ? i>>3:0)));
        }
        qf_buf_free(&b);
    }
}
