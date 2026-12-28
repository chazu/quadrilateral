#include "front/queries.h"
#include "quad/symbolic.h"

enum { SENSOR=QX_WIDTH, QUERY=QX_WIDTH+1, ROLES=QX_WIDTH+2, LOCAL=10, MAX_LAWS=256 };
typedef struct { uint64_t in, out; } Equation;
typedef struct { QiOp op; unsigned z, x, y; } Gate;
static uint64_t bit(unsigned i) { return UINT64_C(1)<<i; }

static bool role(const char *name, Equation *eq)
{
    if (!strcmp(name,"command")) eq->in=bit(QX_DRIVE);
    else if (!strcmp(name,"reading")) eq->out=bit(SENSOR);
    else if (!strcmp(name,"target")) eq->out=bit(QUERY);
    else {
        if ((*name!='x' && *name!='y') || !name[1] || (name[1]=='0' && name[2])) return false;
        unsigned i=0;
        for (const char *s=name+1; *s; s++) {
            if (*s<'0' || *s>'9') return false;
            i=10*i+(*s-'0');
            if (i>=QX_WIDTH) return false;
        }
        if (*name=='x') eq->in=bit(i);
        else eq->out=bit(i);
    }
    return true;
}

static bool fits(Gate p, unsigned row)
{
    unsigned z=(row>>p.z)&1, x=(row>>p.x)&1, y=(row>>p.y)&1;
    switch (p.op) {
    case QI_EQUAL: return z==x;
    case QI_NOT: return z!=x;
    case QI_AND: return z==(x&y);
    case QI_OR: return z==(x|y);
    default: return false;
    }
}

/* Project the private intermediate cells of one law. Values at zero
 * and the unit vectors suggest an equation. Check every other row,
 * including the rejected ones, before accepting it. */
static const char *project(const QIr *ir, unsigned first, const Equation *roles, Equation *eq)
{
    unsigned ids[LOCAL], n=0, external=0, count=0;
    Gate gates[LOCAL];
    const QiProp *source=ir->props+first;
    for (unsigned i=first; i<ir->nprops; i++) {
        const QiProp *p=ir->props+i;
        if (p->phen!=source->phen || strcmp(p->name,source->name)) continue;
        if (count==LOCAL) return "more than ten gates in a source equation";
        if (p->model!=QI_NONE || p->oneway || p->cover) return "unsupported guard or one-way operation";
        bool binary=p->op==QI_AND || p->op==QI_OR;
        if (!binary && p->op!=QI_EQUAL && p->op!=QI_NOT) return "unsupported Boolean operation";
        unsigned slot[3]={0};
        for (unsigned j=0; j<(binary ? 3u:2u); j++) {
            unsigned id=p->cell[j], k=0;
            if (id>=ir->ncells || ir->cells[id].phen!=p->phen) return "crossing equation";
            while (k<n && ids[k]!=id) k++;
            if (k==n) {
                if (n==LOCAL) return "more than ten cells in a source equation";
                ids[n++]=id;
                if (!ir->cells[id].inner) external|=1u<<k;
            }
            slot[j]=k;
        }
        gates[count++]=(Gate){p->op,slot[0],slot[1],slot[2]};
    }
    for (unsigned i=0; i<ir->nprops; i++) {
        const QiProp *p=ir->props+i;
        if (p->phen==source->phen && !strcmp(p->name,source->name)) continue;
        for (unsigned j=0; j<3; j++) for (unsigned k=0; k<n; k++)
            if (p->cell[j]==ids[k] && ir->cells[ids[k]].inner)
                return "shared temporary cannot be projected independently";
    }
    bool admitted[1<<LOCAL]={0};
    for (unsigned row=0; row<(1u<<n); row++) {
        unsigned i=0;
        while (i<count && fits(gates[i],row)) i++;
        if (i==count) admitted[row&external]=true;
    }
    unsigned terms=0;
    for (unsigned j=0; j<n; j++) if ((external&(1u<<j)) && admitted[0]!=admitted[1u<<j]) {
        terms|=1u<<j;
        eq->in^=roles[ids[j]].in;
        eq->out^=roles[ids[j]].out;
    }
    if (!admitted[0]) eq->in^=bit(QX_BIAS);
    for (unsigned row=0; row<(1u<<n); row++)
        if (admitted[row&external]!=(admitted[0]^__builtin_parity(row&terms))) return "non-affine equation";
    return NULL;
}

static void add(Equation *a, Equation b)
{
    a->in^=b.in;
    a->out^=b.out;
}

/* Work on one isolated owner. Keep the source propagators in the IR. */
static const char *lower(const QIr *ir, QiAffine *a, Equation *roles, const char **where)
{
    unsigned owner=a->owner;
    if (ir->phens[owner].nmodels) return "unsupported model guard";
    for (unsigned i=0; i<ir->nports; i++)
        if (ir->ports[i].phen==owner || (ir->ports[i].state==QI_PORT_CONNECTED && ir->ports[i].target_phen==owner))
            return "a physical port can constrain the symbolic relation";
    for (unsigned i=0; i<ir->naliases; i++)
        if (ir->cells[ir->aliases[i].cell].phen==owner) return "shared field alias";
    for (unsigned i=0; i<ir->nkernels; i++)
        if (ir->kernels[i].phen==owner) return "external kernel";
    for (unsigned i=0; i<ir->nops; i++)
        if (ir->ops[i].phen==owner) return "kernel operation";
    uint64_t input=0, output=0;
    for (unsigned i=0; i<ir->ncells; i++) {
        const QiCell *c=ir->cells+i;
        if (c->phen!=owner) continue;
        *where=c->path;
        if (c->domain!=QI_SET || strcmp(ir->enums[c->kind].name,"bool") || c->mask!=3)
            return "expected unconstrained Boolean cells";
        if (c->inner) continue;
        const char *path=strchr(c->path,'.');
        if (!path || !role(path+1,&roles[i])) return "expected xN, yN, command, reading or target";
        if ((roles[i].in&input) || (roles[i].out&output)) return "repeated coordinate";
        input|=roles[i].in;
        output|=roles[i].out;
    }
    *where=ir->phens[owner].name;
    unsigned n=0;
    while (n<QX_WIDTH && (input&bit(n))) n++;
    if (!n || input!=((bit(n)-1)|bit(QX_DRIVE)) ||
        output!=((bit(n)-1)|bit(SENSOR)|bit(QUERY))) return "missing or nonconsecutive coordinates";
    a->width=n;
    Equation pivot[ROLES]={0};
    unsigned laws=0;
    for (unsigned i=0; i<ir->nprops; i++) {
        const QiProp *p=ir->props+i;
        if (p->phen!=owner) {
            for (unsigned j=0; j<3; j++)
                if (p->cell[j]!=QI_NONE && ir->cells[p->cell[j]].phen==owner) return "crossing equation";
            continue;
        }
        *where=p->name;
        unsigned j=0;
        while (j<i && (ir->props[j].phen!=owner || strcmp(ir->props[j].name,p->name))) j++;
        if (j<i) continue;
        if (++laws>MAX_LAWS) return "more than 256 equations";
        Equation e={0};
        const char *why=project(ir,i,roles,&e);
        if (why) return why;
        for (unsigned b=0; b<ROLES; b++) if ((e.out&bit(b)) && pivot[b].out) add(&e,pivot[b]);
        if (!e.out) {
            if (e.in) return "unsupported guard restricts the state or command";
            continue;
        }
        unsigned b=__builtin_ctzll(e.out);
        for (unsigned z=0; z<ROLES; z++) if (pivot[z].out&bit(b)) add(&pivot[z],e);
        pivot[b]=e;
    }
    *where=ir->phens[owner].name;
    for (unsigned b=SENSOR; b<=QUERY; b++)
        if (pivot[b].out!=bit(b) || (pivot[b].in&bit(QX_DRIVE)))
            return "reading and target must be functions of the current state";
    a->reading=pivot[SENSOR].in;
    a->target=pivot[QUERY].in;
    for (unsigned i=0; i<n; i++) {
        if (pivot[i].out) {
            for (unsigned j=0; j<ROLES; j++) if (pivot[i].in&bit(j)) a->column[j]|=bit(i);
        } else {
            uint64_t direction=bit(i);
            for (unsigned j=0; j<n; j++) if (pivot[j].out&bit(i)) direction|=bit(j);
            a->choices.v[a->choices.n++]=direction;
        }
    }
    return NULL;
}

bool qi_compile_affine(Front *f, QIr *ir, const InstInfo **order)
{
    for (size_t i=0; i<f->insts.n; i++) {
        const InstInfo *in=order[i];
        if (!qi_has_role(f,in,"quad.#AffinePlan")) continue;
        const char *name=qi_string(f,ir,in->node,"law");
        unsigned owner=0;
        if (name) while (owner<ir->nphens && strcmp(name,ir->phens[owner].name)) owner++;
        if (ir->affine || !qi_structural(f,in) || (!name && ir->nphens!=1) || owner==ir->nphens) {
            qf_diag(f,true,in->decls.v[0]->loc,"%s: one affine plan must name one Boolean phenomenon",in->name);
            return false;
        }
        QiAffine *a=qf_alloc(ir->mem,sizeof *a);
        a->name=qi_keep_string(ir,in->name);
        a->owner=owner;
        const char *where=ir->phens[owner].name;
        Equation *roles=qf_xcalloc(ir->ncells+1,sizeof *roles);
        const char *why=lower(ir,a,roles,&where);
        free(roles);
        if (why) {
            qf_diag(f,true,in->decls.v[0]->loc,"%s: cannot certify affine law %s: %s",in->name,where,why);
            return false;
        }
        ir->affine=a;
    }
    return true;
}

static void bound(Buf *b, const char *name, unsigned value)
{
    if (value==QX_NEVER) qf_buf_printf(b," %s=never",name);
    else qf_buf_printf(b," %s=%u",name,value);
}

void qi_affine_text(Buf *b, const QIr *ir)
{
    const QiAffine *a=ir->affine;
    if (!a) return;
    uint64_t deps=0;
    for (unsigned i=0; i<a->width; i++) if (a->column[i]) deps|=bit(i);
    qf_buf_printf(b,"affine %s law=%s bits=%u dependencies=%llx choices=%u",a->name,ir->phens[a->owner].name,
                  a->width,(unsigned long long)deps,a->choices.n);
    bound(b,"blind",qx_horizon(a,true,false,true));
    bound(b,"target",qx_horizon(a,true,true,false));
    bound(b,"full",qx_horizon(a,true,true,true));
    qf_buf_printf(b," state_bytes=%zu\n",sizeof(QxBelief));
}
