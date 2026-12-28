#include "check.h"

/* A total affine Boolean relation. Free successor coordinates may be
 * correlated. One independent choice generates each direction in noise. */
#include "linear.h"
typedef struct { uint64_t in,out; } Equation;
static uint64_t bit(unsigned i) { return UINT64_C(1)<<i; }

static unsigned parity(uint64_t x)
{
    unsigned p=0;
    for (;x;x&=x-1) p^=1;
    return p;
}

/* A pivot is the lowest nonzero bit. Eliminate it before inserting. */
uint64_t qa_reduce(const Span *s,uint64_t x)
{
    for (unsigned i=0;i<s->n;i++) {
        uint64_t row=s->v[i];
        if (x&(row&-row)) x^=row;
    }
    return x;
}

static void insert(Span *s,uint64_t x)
{
    x=qa_reduce(s,x);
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

bool qa_lower(const QIr *ir,Affine *a)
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

Belief qa_initial(unsigned n)
{
    Belief b={0};
    for (unsigned i=0;i<n;i++) insert(&b.diff,bit(i));
    return b;
}

uint64_t qa_image(const Affine *a,uint64_t x)
{
    uint64_t v=0;
    for (unsigned i=0;i<a->n;i++) if (x&bit(i)) v^=a->column[i];
    return v;
}

void qa_step(const Affine *a,Belief *b,unsigned command)
{
    if (b->impossible) return;
    b->point=qa_image(a,b->point)^a->column[BIAS];
    Span next=a->noise;
    for (unsigned i=0;i<b->diff.n;i++) insert(&next,qa_image(a,b->diff.v[i]));
    if (command==OMIT) insert(&next,a->column[DRIVE]);
    else if (command) b->point^=a->column[DRIVE];
    b->diff=next;
}

unsigned qa_read_bit(uint64_t form,uint64_t x)
{
    return parity(form&(x|bit(BIAS)));
}

void qa_observe(const Affine *a,Belief *b,unsigned value)
{
    if (b->impossible || value==OMIT) return;
    unsigned need=qa_read_bit(a->reading,b->point)^value;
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

bool qa_known(const Affine *a,const Belief *b,bool full)
{
    if (b->impossible) return false;
    if (full) return !b->diff.n;
    for (unsigned i=0;i<b->diff.n;i++)
        if (parity(a->target&b->diff.v[i])) return false;
    return true;
}

/* Follow one realizable record. For a fixed mask the space of possible
 * differences is independent of the values. Each iteration descends. */
unsigned qa_horizon(const Affine *a,bool drive,bool sensor,bool full)
{
    Belief b=qa_initial(a->n);
    if (sensor) qa_observe(a,&b,qa_read_bit(a->reading,b.point));
    for (unsigned h=0;h<=a->n;h++) {
        if (qa_known(a,&b,full)) return h;
        Span old=b.diff;
        qa_step(a,&b,drive ? 0:OMIT);
        if (sensor) qa_observe(a,&b,qa_read_bit(a->reading,b.point));
        for (unsigned i=0;i<b.diff.n;i++) CHECK(!qa_reduce(&old,b.diff.v[i]));
        if (old.n==b.diff.n) return NEVER;
    }
    CHECK(0);
    return NEVER;
}
