#include "fidelity.h"

static unsigned compress(unsigned x,unsigned mask)
{
    unsigned n=0,k=0;
    for (unsigned i=0;mask;i++,mask>>=1) if (mask&1)
        n|=((x>>i)&1)<<k++;
    return n;
}

/* A transition on codes exists iff all members of each fiber give the
 * same next code for each command. Compute all legal reads at once. */
static void quotient(const Model *m,Representation *r)
{
    r->width=__builtin_popcount(r->keep);
    r->fields=(1u<<m->outputs)-1;
    r->depth=UNBOUNDED;
    for (unsigned x=0;x<(1u<<m->bits);x++) {
        unsigned a=r->encode[x]=compress(x,r->keep);
        if (r->fiber[a]) r->fields&=~(r->value[a]^m->value[x]);
        r->value[a]=m->value[x];
        r->fiber[a]|=bit(x);
    }
    for (unsigned a=0;a<(1u<<r->width);a++) {
        uint64_t states=r->fiber[a];
        bool first=true;
        while (states) {
            unsigned x=take_bit(&states);
            for (unsigned u=0;u<(1u<<m->controls);u++) {
                unsigned next=r->encode[__builtin_ctzll(m->post[x][u])];
                if (!first && next!=r->next[a][u]) r->blocked="hidden-dependency";
                r->next[a][u]=next;
            }
            first=false;
        }
    }
}

/* After h equal commands, pairs contains exactly the possible endpoint
 * pairs from arbitrary starts. Only the last projection is retained.
 * Test equality there, never at intermediate points in the suffix. */
static void horizons(const Model *m,Fidelity *f)
{
    unsigned n=1u<<m->bits;
    uint64_t pairs[STATES]={0};
    for (unsigned i=0;i<n;i++) pairs[i]=n==64 ? UINT64_MAX:bit(n)-1;
    for (unsigned h=0;;h++) {
        bool unresolved=false;
        for (unsigned i=0;i<f->count;i++) {
            Representation *r=&f->item[i];
            if (r->blocked || r->depth!=UNBOUNDED) continue;
            unsigned x=0;
            while (x<n && !(pairs[x]&~bit(x)&r->fiber[r->encode[x]])) x++;
            if (x==n) r->depth=h;
            else unresolved=true;
        }
        if (!unresolved) break;
        uint64_t next[STATES]={0};
        for (unsigned x=0;x<n;x++) {
            uint64_t ys=pairs[x];
            while (ys) {
                unsigned y=take_bit(&ys);
                for (unsigned u=0;u<(1u<<m->controls);u++)
                    next[__builtin_ctzll(m->post[x][u])]|=m->post[y][u];
            }
        }
        if (!memcmp(next,pairs,sizeof pairs)) break;
        memcpy(pairs,next,sizeof pairs);
    }
}

bool prove_fidelity(const Model *m,Fidelity *f)
{
    unsigned full=0;
    for (unsigned i=0;i<f->count;i++) full+=f->item[i].keep==(1u<<m->bits)-1;
    if (full!=1) {
        fprintf(stderr,"fidelity: declare exactly one representation of all registers\n");
        return false;
    }
    if (m->readings || (m->initial&(m->initial-1))) f->fallback="external-evidence-or-uncertain-prior";
    for (unsigned x=0;x<(1u<<m->bits);x++) for (unsigned u=0;u<(1u<<m->controls);u++) {
        uint64_t ys=m->post[x][u];
        if (!ys || (ys&(ys-1))) f->fallback="requires-total-function";
        while (ys) if ((m->value[x]^m->value[take_bit(&ys)])&f->required) {
            fprintf(stderr,"fidelity: invariant changes at state %u command %u\n",x,u);
            return false;
        }
    }
    if (f->fallback) return true;
    for (unsigned i=0;i<f->count;i++) {
        Representation *r=&f->item[i];
        quotient(m,r);
        if (f->required&~r->fields) r->blocked="missing-invariant";
    }
    horizons(m,f);
    for (unsigned i=0;i<f->count;i++) {
        Representation *r=&f->item[i];
        if (r->blocked) continue;
        if (r->depth==UNBOUNDED) r->blocked="persistent-under-switching";
        else if (r->depth>m->capacity) r->blocked="insufficient-history";
        else if (r->depth>f->history) f->history=r->depth;
    }
    return true;
}

static bool projection(const Model *m,const char *s,unsigned *mask)
{
    if (!strcmp(s,"*")) { *mask=(1u<<m->bits)-1; return true; }
    if (!strcmp(s,"-")) return true;
    while (*s) {
        size_t len=strcspn(s," ");
        unsigned i=0;
        while (i<m->bits && (strlen(m->before[i].name)!=len || strncmp(m->before[i].name,s,len))) i++;
        if (i==m->bits || (*mask&(1u<<i))) return false;
        *mask|=1u<<i;
        s+=len;
        s+=strspn(s," ");
    }
    return *mask!=0;
}

bool compile_fidelity(Model *m,const InstInfo **order)
{
    Front *front=m->front;
    unsigned rep=type_lookup(front,qf_sym(front,"#Representation"));
    unsigned inv=type_lookup(front,qf_sym(front,"#Invariant"));
    for (size_t j=0;j<front->insts.n;j++) {
        const InstInfo *in=order[j];
        bool model=is_subtype(front,in->node->type,rep);
        if (!model && !is_subtype(front,in->node->type,inv)) continue;
        if (!m->fidelity) { m->fidelity=calloc(1,sizeof *m->fidelity); CHECK(m->fidelity); }
        Fidelity *f=m->fidelity;
        if (model) {
            if (f->count==REPRESENTATIONS) {
                fprintf(stderr,"at most %d representations\n",REPRESENTATIONS);
                return false;
            }
            Representation *r=&f->item[f->count++];
            r->name=in->name;
            const QfNode *v=node_arc(in->node,feat_lookup(front,qf_sym(front,"cost")));
            if (!v || !(v->flags&NF_VALUE) || v->lo!=v->hi || v->lo<1 || v->lo>UINT32_MAX ||
                !projection(m,plan_text(front,in->node,"keep"),&r->keep)) {
                fprintf(stderr,"%s: expected register names and a positive cost\n",in->name);
                return false;
            }
            r->cost=v->lo;
        } else {
            const char *s=plan_text(front,in->node,"field");
            unsigned i=0;
            while (i<m->outputs && strcmp(m->observe[i].name,s)) i++;
            if (i==m->outputs) {
                fprintf(stderr,"%s: unknown invariant field\n",in->name);
                return false;
            }
            f->required|=1u<<i;
        }
    }
    return !m->fidelity || prove_fidelity(m,m->fidelity);
}

const Representation *select_representation(const Fidelity *f,unsigned demand)
{
    const Representation *best=NULL;
    for (unsigned i=0;i<f->count;i++) {
        const Representation *r=&f->item[i];
        if (r->blocked || (demand&~r->fields)) continue;
        if (!best || r->cost<best->cost || (r->cost==best->cost && r->width<best->width)) best=r;
    }
    CHECK(best);
    return best;
}

unsigned reconstruct(const Model *m,const Representation *r,unsigned code,
                     const uint8_t *inputs,unsigned count,uint64_t *work)
{
    CHECK(count<=r->depth);
    uint64_t states=count<r->depth ? m->initial:m->filter[0];
    for (unsigned j=0;j<count;j++) {
        uint64_t after=0;
        while (states) {
            after|=m->post[take_bit(&states)][inputs[j]];
            (*work)++;
        }
        states=after;
    }
    states&=r->fiber[code];
    CHECK(states && !(states&(states-1)));
    return take_bit(&states);
}

void explain_fidelity(const Model *m,FILE *out)
{
    const Fidelity *f=m->fidelity;
    if (!f) return;
    if (f->fallback) { fprintf(out,"fidelity fallback=joint reason=%s\n",f->fallback); return; }
    fprintf(out,"fidelity commands=raw history=%u invariant_mask=%u\n",f->history,f->required);
    for (unsigned i=0;i<f->count;i++) {
        const Representation *r=&f->item[i];
        fprintf(out,"representation %s cost=%u bits=%u status=%s",r->name,r->cost,r->width,
                r->blocked ? r->blocked:"eligible");
        if (r->depth!=UNBOUNDED) fprintf(out," depth=%u",r->depth);
        fprintf(out," fields=");
        for (unsigned j=0;j<m->outputs;j++) if (r->fields&(1u<<j)) fprintf(out," %s",m->observe[j].name);
        fputc('\n',out);
    }
}
