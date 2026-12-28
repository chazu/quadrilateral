#include "quad/fidelity.h"
#include "front/queries.h"
#include "observe/finite.h"

/* The endpoint code is the only retained observation of hidden state.
 * Do not assume access to old codes at intermediate boundaries. */
static unsigned horizon(const QiRelation *r, QpCertificate *proof)
{
    uint64_t pairs[QP_STATES]={0};
    unsigned n=1u<<r->registers;
    for (unsigned i=0; i<n; i++) pairs[i]=qp_universe(r);
    for (unsigned h=0;;h++) {
        bool ambiguous=false;
        uint64_t next[QP_STATES]={0};
        for (unsigned x=0; x<n; x++) {
            uint64_t rest=pairs[x];
            while (rest) {
                unsigned y=qp_first_bit(&rest);
                if (x!=y && !((x^y)&proof->keep)) {
                    ambiguous=true;
                    proof->left=x;
                    proof->right=y;
                }
                for (unsigned u=0; u<(1u<<r->commands); u++)
                    next[__builtin_ctzll(r->next[x][u])]|=r->next[y][u];
            }
        }
        if (!ambiguous) return h;
        if (!memcmp(next,pairs,sizeof pairs)) return QP_PERSISTENT;
        memcpy(pairs,next,sizeof pairs);
    }
}

QwStatus qp_certify(const QiRelation *r, unsigned keep, unsigned invariants, QpCertificate *out)
{
    if (!r || !out || r->registers>QP_REGISTERS || r->commands>QP_COMMANDS ||
        r->outputs>QP_FIELDS || keep>=(1u<<r->registers) || (invariants&~qp_fields(r))) return QW_ETYPE;
    *out=(QpCertificate){.keep=keep,.width=__builtin_popcount(keep),.fields=qp_fields(r),.depth=QP_UNKNOWN};
    if (!r->total || !r->deterministic || r->readings || (r->prior&(r->prior-1))) {
        out->refused="requires known seed and a deterministic total law without external readings";
        return QW_OK;
    }
    for (unsigned x=0; x<(1u<<r->registers); x++) {
        unsigned representative=x&keep;
        unsigned difference=r->value[x]^r->value[representative];
        out->fields &= ~difference;
        if (difference&invariants) { out->left=x; out->right=representative; }
    }
    for (unsigned x=0; x<(1u<<r->registers); x++) {
        unsigned representative=x&keep;
        for (unsigned u=0; u<(1u<<r->commands); u++) {
            uint64_t left=r->next[x][u], right=r->next[representative][u];
            if (!left || !right || (left&(left-1)) || (right&(right-1)) ||
                ((left|right)&~qp_universe(r))) return QW_ETYPE;
            unsigned y=__builtin_ctzll(left), z=__builtin_ctzll(right);
            if ((r->value[x]^r->value[y])&invariants) {
                out->refused="invariant changes under the detailed law";
                out->left=x; out->right=y; out->command=u;
                return QW_OK;
            }
            if ((y^z)&keep) {
                out->refused="hidden causal dependency";
                out->left=x; out->right=representative; out->command=u;
                return QW_OK;
            }
        }
    }
    if (invariants&~out->fields) out->refused="missing invariant";
    else if (out->width==r->registers) out->depth=0;
    else if (!r->proof_budget) out->refused="proof budget";
    else {
        out->depth=horizon(r,out);
        if (out->depth==QP_PERSISTENT) out->refused="persistent ambiguity";
        else if (out->depth>r->history) out->refused="insufficient history";
    }
    return QW_OK;
}

uint32_t qp_representation(const QiRelation *r, const char *name)
{
    if (r && r->fidelity && name) for (unsigned i=0; i<r->fidelity->count; i++)
        if (!strcmp(r->fidelity->items[i].name,name)) return i;
    return QI_NONE;
}

static bool mask(const QiRelation *r, const char *s, unsigned *out)
{
    if (!s) return false;
    if (!strcmp(s,"*")) { *out=(1u<<r->registers)-1; return true; }
    if (!strcmp(s,"-")) { *out=0; return true; }
    *out=0;
    while (*s) {
        size_t n=strcspn(s," ");
        unsigned j=0;
        while (j<r->registers && (strlen(r->reg[j].before.name)!=n || strncmp(r->reg[j].before.name,s,n))) j++;
        if (j==r->registers || (*out&(1u<<j))) return false;
        *out|=1u<<j;
        s+=n;
        s+=strspn(s," ");
    }
    return *out!=0;
}

static unsigned output(const QIr *ir, const char *key)
{
    uint32_t observation=qo_find(ir,key);
    const QiRelation *r=ir->relation;
    for (unsigned i=0; i<r->outputs; i++) if (r->field[i]==observation) return i;
    return QI_NONE;
}

static bool map_values(const char *s, unsigned n, uint8_t *out)
{
    if (!s) { for (unsigned i=0; i<n; i++) out[i]=i; return true; }
    for (unsigned i=0; i<n; i++) {
        if (*s<'0' || *s>'9') return false;
        unsigned x=0;
        while (*s>='0' && *s<='9') {
            x=x*10+(*s++-'0');
            if (x>=n) return false;
        }
        out[i]=x;
        if (i<n-1 && *s!=' ') return false;
        s+=strspn(s," ");
    }
    return !*s;
}

static bool check_schedule(Front *f, QIr *ir, const InstInfo *in, QpSchedule *s)
{
    const QiRelation *r=ir->relation;
    const QfNode *node=in->node, *v=qi_field(f,node,"recorded");
    const char *name=qi_string(f,ir,node,"command");
    if (!name || !v || !qi_structural(f,in)) return false;
    s->name=qi_keep_string(ir,in->name);
    const char *value=f->types.v[v->type].name;
    if (strcmp(value,"true") && strcmp(value,"false")) return false;
    s->recorded=!strcmp(value,"true");
    while (s->command<r->commands && strcmp(name,r->command[s->command].name)) s->command++;
    if (s->command==r->commands || !mask(r,qi_string(f,ir,node,"keep"),&s->keep) ||
        !qi_count(f,node,"dwell",1,8,1,&s->dwell) || !qi_count(f,node,"modes",1,3,3,&s->allowed) ||
        !map_values(qi_string(f,ir,node,"map0"),1u<<r->registers,s->map[0]) ||
        !map_values(qi_string(f,ir,node,"map1"),1u<<r->registers,s->map[1])) return false;
    return qp_schedule_bound(r,s,&s->depth)==QW_OK;
}

/* A physical representation realizes each retained register as a
 * Boolean cell named after the register below one active model. */
static bool bind_model(const QIr *ir, QiFidelity *s, QiRepresentation *rep,
                       const char *owner, const char *name)
{
    const QiRelation *r=ir->relation;
    if (!owner && !name) return s->owner==QI_NONE;
    if (!owner || !name || r->lanes!=1 || (s->count>1 && s->owner==QI_NONE)) return false;
    unsigned p=0;
    while (p<ir->nphens && strcmp(owner,ir->phens[p].name)) p++;
    if (p==ir->nphens || (s->owner!=QI_NONE && s->owner!=p)) return false;
    s->owner=p;
    const QiPhen *subject=&ir->phens[p];
    unsigned m=0;
    while (m<subject->nmodels && strcmp(subject->models[m],name)) m++;
    if (m==subject->nmodels || (rep->proof.width==r->registers && m!=subject->start)) return false;
    for (unsigned j=0; j+1<s->count; j++) if (!strcmp(s->items[j].model,name)) return false;
    rep->model=subject->models[m];
    for (unsigned j=0; j<r->registers; j++) {
        rep->cells[j]=QI_NONE;
        if (!(rep->proof.keep & (1u<<j))) continue;
        Buf path={0};
        qf_buf_printf(&path,"%s.%s.%s",owner,name,r->reg[j].before.name);
        uint32_t i=qi_cell_index(ir,path.s);
        qf_buf_free(&path);
        if (i==QI_NONE) return false;
        const QiCell *cell=ir->cells+i;
        if (cell->phen!=p || cell->model!=m || cell->domain!=QI_SET || cell->derived ||
            cell->mask!=3 || strcmp(ir->enums[cell->kind].name,"bool")) return false;
        for (unsigned k=0; k<j; k++) if (rep->cells[k]==i) return false;
        rep->cells[j]=i;
    }
    return true;
}

bool qi_compile_fidelity(Front *f, QIr *ir, const InstInfo **order)
{
    QiRelation *r=ir->relation;
    unsigned n=0, invariants=0, checks=0;
    for (size_t i=0; i<f->insts.n; i++) {
        const InstInfo *in=order[i];
        n+=qi_has_role(f,in,"quad.#Representation");
        checks+=qi_has_role(f,in,"quad.#ScheduleCheck");
        if (qi_has_role(f,in,"quad.#Invariant")) {
            uint32_t k=r ? output(ir,qi_string(f,ir,in->node,"field")) : QI_NONE;
            if (!qi_structural(f,in) || k==QI_NONE) {
                qf_diag(f,true,in->decls.v[0]->loc,"%s: invariant requires a declared finite field",in->name);
                return false;
            }
            invariants|=1u<<k;
        }
    }
    if (!n && !invariants && !checks) return true;
    if (!r || !n || n>64 || checks>64 || r->authority) {
        qf_diag(f,true,order[0]->decls.v[0]->loc,"representations require one observation law and at most 64 models");
        return false;
    }
    QiFidelity *plan=qf_alloc(ir->mem,sizeof *plan);
    plan->required=invariants;
    plan->owner=plan->full=QI_NONE;
    plan->items=qf_alloc(ir->mem,n*sizeof *plan->items);
    if (!r->deterministic || !r->total || r->readings || (r->prior&(r->prior-1)))
        plan->fallback="joint evaluation for ambiguous state, external evidence or a partial law";
    for (size_t i=0; i<f->insts.n; i++) {
        const InstInfo *in=order[i];
        if (!qi_has_role(f,in,"quad.#Representation")) continue;
        QiRepresentation *rep=&plan->items[plan->count++];
        rep->name=qi_keep_string(ir,in->name);
        unsigned keep;
        const char *guard=qi_string(f,ir,in->node,"when");
        rep->guard=guard ? output(ir,guard) : QI_NONE;
        if (!qi_structural(f,in) || !mask(r,qi_string(f,ir,in->node,"keep"),&keep) ||
            (guard && rep->guard==QI_NONE) || !qi_count(f,in->node,"cost",1,UINT32_MAX,0,&rep->cost) ||
            qp_certify(r,keep,invariants,&rep->proof)) {
            qf_diag(f,true,in->decls.v[0]->loc,"%s: invalid projection, guard or cost",in->name);
            return false;
        }
        if (rep->proof.width==r->registers) {
            if (plan->full!=QI_NONE || guard || (rep->proof.refused && !plan->fallback)) {
                qf_diag(f,true,in->decls.v[0]->loc,"%s: expected one unconditional detailed model preserving every invariant",in->name);
                return false;
            }
            plan->full=plan->count-1;
        }
        if (guard && !(rep->proof.fields&(1u<<rep->guard))) rep->proof.refused="unobservable applicability guard";
        if (!bind_model(ir,plan,rep,qi_string(f,ir,in->node,"owner"),qi_string(f,ir,in->node,"model"))) {
            qf_diag(f,true,in->decls.v[0]->loc,"%s: this representation requires a checked world map",in->name);
            return false;
        }
    }
    if (plan->full==QI_NONE) {
        qf_diag(f,true,order[0]->decls.v[0]->loc,"declare one unconditional complete representation");
        return false;
    }
    if (checks) plan->schedule=qf_alloc(ir->mem,checks*sizeof *plan->schedule);
    for (size_t j=0; j<f->insts.n; j++) if (qi_has_role(f,order[j],"quad.#ScheduleCheck")) {
        if (!check_schedule(f,ir,order[j],plan->schedule+plan->checks++)) {
            qf_diag(f,true,order[j]->decls.v[0]->loc,"%s: invalid mode, dwell or map",order[j]->name);
            return false;
        }
    }
    r->fidelity=plan;
    return true;
}

void qi_fidelity_text(Buf *b, const QIr *ir)
{
    const QiRelation *r=ir->relation;
    const QiFidelity *s=r->fidelity;
    if (!s) return;
    if (s->fallback) qf_buf_printf(b,"fidelity fallback %s\n",s->fallback);
    for (uint32_t i=0; i<s->count; i++) {
        const QiRepresentation *v=s->items+i;
        const QpCertificate *p=&v->proof;
        qf_buf_printf(b,"representation %s bits=%u cost=%u",v->name,p->width,v->cost);
        if (v->model) qf_buf_printf(b," model=%s.%s",ir->phens[s->owner].name,v->model);
        if (p->depth<QP_UNKNOWN) qf_buf_printf(b," depth=%u",p->depth);
        if (v->guard!=QI_NONE) qf_buf_printf(b," when=%s",ir->observations[r->field[v->guard]].name);
        if (p->refused) {
            qf_buf_printf(b," refused: %s",p->refused);
            if (p->left!=p->right) qf_buf_printf(b," (states %u,%u)",p->left,p->right);
            if (!strcmp(p->refused,"hidden causal dependency")) qf_buf_printf(b," command %u",p->command);
        } else {
            qf_buf_puts(b," preserves");
            for (unsigned j=0; j<r->outputs; j++) if (p->fields&(1u<<j))
                qf_buf_printf(b," %s",ir->observations[r->field[j]].name);
        }
        qf_buf_putc(b,'\n');
    }
    for (unsigned i=0; i<s->checks; i++) {
        const QpSchedule *p=s->schedule+i;
        qf_buf_printf(b,"schedule %s mode=%s recorded=%s dwell=%u depth=",p->name,
                      r->command[p->command].name,p->recorded?"yes":"no",p->dwell);
        if (p->depth<QP_UNKNOWN) qf_buf_printf(b,"%u\n",p->depth);
        else qf_buf_puts(b,p->depth==QP_UNKNOWN ? "unknown\n":"persistent\n");
    }
}
