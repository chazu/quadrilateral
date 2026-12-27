#include "projection.h"

/* Each gate computes a support count and one private witness. The circuit
 * is acyclic even if the original constraints have a feedback loop. */
typedef enum { INPUT, PRODUCT, CHOICE } Op;
typedef struct {
    Answer result;
    unsigned left,right,cell;
    Op op;
} Gate;

typedef struct { uint64_t scope; unsigned row[TUPLES]; } Factor;
struct Projection {
    unsigned n, size, cap, width, outputs;
    uint8_t mask[BOOL_CELLS];
    Gate *g;
    unsigned output[TUPLES];
};

static uint64_t bit(unsigned x) { return UINT64_C(1)<<x; }

static unsigned size(uint64_t x)
{
    unsigned n=0;
    for (;x;x&=x-1) n++;
    return n;
}

/* Convert between local tuple positions and global cell numbers. */
static unsigned pack(uint64_t cells,uint64_t scope)
{
    unsigned row=0;
    for (unsigned i=0;scope;i++,scope&=scope-1)
        if (cells&(scope&-scope)) row|=1u<<i;
    return row;
}

static uint64_t scatter(unsigned row,uint64_t scope)
{
    uint64_t cells=0;
    for (;scope;scope&=scope-1,row>>=1)
        if (row&1) cells|=scope&-scope;
    return cells;
}

static unsigned gate(Projection *p,Op op,unsigned left,unsigned right,unsigned cell)
{
    if (op==PRODUCT) {
        if (!left || !right) return 0;
        if (left==1) return right;
        if (right==1) return left;
    } else if (op==CHOICE && !left && !right) return 0;
    if (p->size==p->cap) {
        p->cap=p->cap ? p->cap*2:128;
        p->g=realloc(p->g,p->cap*sizeof *p->g);
        CHECK(p->g);
    }
    p->g[p->size]=(Gate){.left=left,.right=right,.cell=cell,.op=op};
    return p->size++;
}

static bool constraint(const QiProp *prop,Factor *f,unsigned cells)
{
    if (prop->model!=QI_NONE || prop->oneway || prop->cover) return false;
    unsigned z=prop->cell[0], x=prop->cell[1], y=prop->cell[2];
    if (z>=cells || x>=cells || (y!=QI_NONE && y>=cells)) return false;
    if ((prop->op==QI_AND || prop->op==QI_OR) && y==QI_NONE) return false;
    f->scope=bit(z)|bit(x);
    if (y!=QI_NONE) f->scope|=bit(y);
    unsigned rows=1u<<size(f->scope);
    for (unsigned i=0;i<rows;i++) {
        uint64_t row=scatter(i,f->scope);
        bool a=row&bit(x), b=y!=QI_NONE && (row&bit(y)), c=row&bit(z);
        switch (prop->op) {
        case QI_EQUAL: f->row[i]=c==a; break;
        case QI_NOT: f->row[i]=c!=a; break;
        case QI_AND: f->row[i]=c==(a&&b); break;
        case QI_OR: f->row[i]=c==(a||b); break;
        case QI_IN_SET: f->row[i]=c==!!(prop->mask&bit(a)); break;
        default: return false;
        }
    }
    return true;
}

/* Multiply just the factors containing v, or all residual factors for
 * the final output. Every occurrence of one port uses one assignment. */
static unsigned join(Projection *p,const Factor *f,unsigned count,uint64_t v,uint64_t row)
{
    unsigned product=1;
    for (unsigned i=0;i<count && product;i++) if (!v || (f[i].scope&v))
        product=gate(p,PRODUCT,product,f[i].row[pack(row,f[i].scope)],0);
    return product;
}

static bool eliminate(Projection *p,Factor *f,unsigned count,uint64_t keep)
{
    uint64_t hidden=(bit(p->n)-1)&~keep;
    while (hidden) {
        unsigned best=BAG+1, field=0;
        uint64_t bag=0;
        for (unsigned j=0;j<p->n;j++) if (hidden&bit(j)) {
            uint64_t mask=0;
            for (unsigned i=0;i<count;i++) if (f[i].scope&bit(j)) mask|=f[i].scope;
            unsigned n=size(mask);
            if (n<best) { best=n; field=j; bag=mask; }
        }
        if (!best || best>BAG) return false;
        if (best>p->width) p->width=best;
        uint64_t v=bit(field);
        Factor result={.scope=bag&~v};
        for (unsigned i=0;i<(1u<<(best-1));i++) {
            uint64_t row=scatter(i,result.scope);
            unsigned a=join(p,f,count,v,row), b=join(p,f,count,v,row|v);
            result.row[i]=gate(p,CHOICE,a,b,field);
        }
        unsigned k=0;
        for (unsigned i=0;i<count;i++) if (!(f[i].scope&v)) f[k++]=f[i];
        f[k++]=result;
        count=k;
        hidden&=~v;
    }
    p->outputs=1u<<size(keep);
    for (unsigned i=0;i<p->outputs;i++)
        p->output[i]=join(p,f,count,0,scatter(i,keep));
    return true;
}

Projection *project(const QIr *ir,uint64_t keep)
{
    if (ir->ncells>BOOL_CELLS || ir->nprops>128 || ir->nkernels || ir->nops ||
        keep>=bit(ir->ncells) || size(keep)>BAG) return NULL;
    for (unsigned i=0;i<ir->nphens;i++) if (ir->phens[i].nmodels) return NULL;
    for (unsigned i=0;i<ir->ncells;i++) {
        const QiCell *c=&ir->cells[i];
        if (c->domain!=QI_SET || strcmp(ir->enums[c->kind].name,"bool")) return NULL;
    }
    Projection *p=calloc(1,sizeof *p);
    CHECK(p);
    p->n=ir->ncells;
    p->width=size(keep);
    unsigned n=p->n+ir->nprops;
    Factor *f=calloc(n,sizeof *f);
    CHECK(f);
    /* Constants empty and unit have indices zero and one. */
    gate(p,INPUT,0,0,0);
    gate(p,INPUT,0,0,0);
    p->g[1].result.count=1;
    for (unsigned i=0;i<p->n;i++) {
        p->mask[i]=ir->cells[i].mask;
        f[i].scope=bit(i);
        for (unsigned b=0;b<2;b++) f[i].row[b]=gate(p,INPUT,0,0,i);
    }
    bool ok=true;
    for (unsigned i=0;i<ir->nprops;i++) ok&=constraint(&ir->props[i],&f[i+p->n],p->n);
    if (!ok || !eliminate(p,f,n,keep)) { release(p); p=NULL; }
    free(f);
    return p;
}

void release(Projection *p) { free(p->g); free(p); }
unsigned width(const Projection *p) { return p->width; }
unsigned gates(const Projection *p) { return p->size; }

Answer answer(const Projection *p,unsigned row)
{
    CHECK(row<p->outputs);
    return p->g[p->output[row]].result;
}

void evaluate(Projection *p,const uint8_t *domains)
{
    for (unsigned i=0;i<p->n;i++) for (unsigned b=0;b<2;b++)
        p->g[2+2*i+b].result.count=!!(domains[i]&p->mask[i]&(1u<<b));
    for (unsigned i=2+2*p->n;i<p->size;i++) {
        Gate *g=&p->g[i];
        Answer a=p->g[g->left].result,b=p->g[g->right].result;
        if (g->op==PRODUCT)
            g->result=(Answer){a.count*b.count,a.witness|b.witness};
        else
            g->result=(Answer){a.count+b.count,a.count ? a.witness:b.witness|bit(g->cell)};
    }
}
