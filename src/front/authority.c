#include "front/queries.h"
#include "observe/finite.h"
#include "quad/authority.h"

QwStatus qa_strategy(const QiRelation *r, uint32_t allowed, QiAuthority *out)
{
    if (!r || !out || !allowed || r->commands>QP_COMMANDS || r->registers>QP_REGISTERS ||
        allowed>=(1u<<(1u<<r->commands))) return QW_ETYPE;
    *out=(QiAuthority){.allowed=allowed,.winning=qp_universe(r)};
    /* Simultaneous removals give the shortest guaranteed losing round.
     * The environment can force every response into an earlier round. */
    for (unsigned round=1;;round++) {
        uint64_t todo=out->winning, drop=0;
        while (todo) {
            unsigned x=qp_first_bit(&todo);
            for (unsigned u=0; u<(1u<<r->commands); u++) {
                if (!(allowed&(1u<<u)) || (r->next[x][u]&out->winning)) continue;
                out->removed[x]=round;
                out->defeating[x]=u;
                drop|=qp_bit(x);
                break;
            }
        }
        if (!drop) break;
        out->winning &= ~drop;
    }
    uint64_t todo=out->winning;
    while (todo) {
        unsigned x=qp_first_bit(&todo);
        for (unsigned u=0; u<(1u<<r->commands); u++) if (allowed & (1u<<u))
            out->choice[x][u]=__builtin_ctzll(r->next[x][u]&out->winning);
    }
    return QW_OK;
}

QwStatus qa_choose(const QiRelation *r, unsigned state, unsigned command, uint64_t *legal, unsigned *choice)
{
    if (!r || !r->authority) return QW_EOWNER;
    const QiAuthority *a=r->authority;
    if (state>=(1u<<r->registers) || command>=(1u<<r->commands) ||
        !(a->allowed & (1u<<command))) return QW_ETYPE;
    if (!(a->winning & qp_bit(state))) return QW_EINAPPLICABLE;
    if (legal) *legal=r->next[state][command]&a->winning;
    if (choice) *choice=a->choice[state][command];
    return QW_OK;
}

static bool equal(const char *s, const char *v) { return s && !strcmp(s,v); }

static int schedule_order(const void *left, const void *right)
{
    const QiScheduled *a=left,*b=right;
    if (a->at!=b->at) return a->at<b->at ? -1 : 1;
    if ((a->cell==QI_NONE)!=(b->cell==QI_NONE)) return a->cell==QI_NONE ? 1 : -1;
    unsigned i=a->cell==QI_NONE ? a->owner : a->cell, j=b->cell==QI_NONE ? b->owner : b->cell;
    return (i>j)-(i<j);
}

static bool schedule(Front *f, QIr *ir, const InstInfo **order, QiAuthority *a)
{
    for (size_t i=0; i<f->insts.n; i++) {
        const InstInfo *in=order[i];
        bool input=qi_has_role(f,in,"quad.#CommitInput");
        bool change=qi_has_role(f,in,"quad.#CommitSwitch");
        if (!input && !change) continue;
        const QfNode *node=in->node;
        if (!a || (input && change) || !qi_structural(f,in)) goto bad;
        if (!a->schedule) a->schedule=qf_alloc(ir->mem,f->insts.n*sizeof *a->schedule);
        QiScheduled *e=a->schedule+a->scheduled++;
        e->name=qi_keep_string(ir,in->name);
        e->cell=e->owner=e->model=QI_NONE;
        if (!qi_count(f,node,"at",1,ir->relation->history-1,0,&e->at)) goto bad;
        if (input) {
            e->cell=qi_cell_index(ir,qi_string(f,ir,node,"path"));
            const QfNode *v=qi_field(f,node,"value");
            if (e->cell==QI_NONE || !v || !(v->flags&NF_VALUE) || v->lo==Q_NINF ||
                v->hi==Q_INF || f->types.v[v->type].kind!=TK_KIND) goto bad;
            const QiCell *c=ir->cells+e->cell;
            if (c->domain!=QI_INTERVAL || c->derived || c->stock || c->model!=QI_NONE ||
                strcmp(ir->kinds[c->kind].name,f->types.v[v->type].name)) goto bad;
            e->value=(QInterval){v->lo,v->hi};
        } else {
            const char *name=qi_string(f,ir,node,"owner"), *model=qi_string(f,ir,node,"model");
            if (!model || !name) goto bad;
            unsigned p=0;
            while (p<ir->nphens && strcmp(ir->phens[p].name,name)) p++;
            if (p==ir->nphens) goto bad;
            unsigned m=0;
            while (m<ir->phens[p].nmodels && strcmp(ir->phens[p].models[m],model)) m++;
            if (m==ir->phens[p].nmodels) goto bad;
            e->owner=p;
            e->model=m;
        }
        continue;
bad:
        qf_diag(f,true,in->decls.v[0]->loc,"%s: a scheduled commitment needs an authority, reachable positive tick and typed base input or model",in->name);
        return false;
    }
    if (!a || !a->scheduled) return true;
    qsort(a->schedule,a->scheduled,sizeof *a->schedule,schedule_order);
    for (unsigned i=1; i<a->scheduled; i++) if (!schedule_order(a->schedule+i-1,a->schedule+i)) {
        qf_diag(f,true,order[0]->decls.v[0]->loc,"%s and %s target the same cell or owner at tick %u",
                a->schedule[i-1].name,a->schedule[i].name,a->schedule[i].at);
        return false;
    }
    return true;
}

bool qi_compile_authority(Front *f, QIr *ir, const InstInfo **order)
{
    QiRelation *r=ir->relation;
    QiAuthority *compiled=NULL;
    for (size_t i=0; i<f->insts.n; i++) {
        const InstInfo *in=order[i];
        if (!qi_has_role(f,in,"quad.#Authority")) continue;
        const QfNode *node=in->node;
        if (!r || r->authority || r->lanes!=1 || !r->history || r->readings || !r->prior ||
            (r->prior&(r->prior-1)) || strlen(in->name)>255 || !qi_structural(f,in) ||
            !equal(qi_string(f,ir,node,"reads"),"state") ||
            !equal(qi_string(f,ir,node,"choose"),"successor") ||
            !equal(qi_string(f,ir,node,"publish"),"batch")) goto bad;
        const char *inputs=qi_string(f,ir,node,"inputs");
        uint32_t mask=(1u<<(1u<<r->commands))-1, allowed=0;
        if (equal(inputs,"all")) {
            if (!qi_count(f,node,"allowed",mask,mask,mask,&allowed)) goto bad;
        } else if (!equal(inputs,"set") || !qi_count(f,node,"allowed",1,mask,0,&allowed)) goto bad;
        QiAuthority *a=qf_alloc(ir->mem,sizeof *a);
        if (qa_strategy(r,allowed,a) ||
            !qi_count(f,node,"corrections",0,r->history,r->history,&a->corrections)) goto bad;
        a->name=qi_keep_string(ir,in->name);
        compiled=a;
        r->authority=a;
        continue;
bad:
        qf_diag(f,true,in->decls.v[0]->loc,
            "%s: authority requires a singleton prior, one lane, history, state reads, all or set inputs, successor choice and batch publication",in->name);
        return false;
    }
    return schedule(f,ir,order,compiled);
}

void qi_authority_text(Buf *b, const QIr *ir)
{
    const QiRelation *r=ir->relation;
    const QiAuthority *a=r->authority;
    if (!a) return;
    qf_buf_printf(b,"authority %s input-mask=%x reads=state choose=successor publish=batch strategy=%s\n",
                  a->name,a->allowed,(a->winning & r->prior) ? "causal" : "refused");
    qf_buf_printf(b,"journal rows=%u corrections=%u\n",r->history,a->corrections);
    for (unsigned i=0; i<a->scheduled; i++) {
        const QiScheduled *e=a->schedule+i;
        if (e->cell!=QI_NONE) {
            const QiCell *c=ir->cells+e->cell;
            qf_buf_printf(b,"scheduled input %s tick=%u cell=%s %s [%lld,%lld]\n",e->name,e->at,c->path,
                          ir->kinds[c->kind].name,(long long)e->value.lo,(long long)e->value.hi);
        } else qf_buf_printf(b,"scheduled switch %s tick=%u owner=%s model=%s\n",e->name,e->at,
                             ir->phens[e->owner].name,ir->phens[e->owner].models[e->model]);
    }
    for (unsigned x=0; x<(1u<<r->registers); x++) {
        if (a->removed[x]) {
            qf_buf_printf(b,"state=%u removed=%u defeating-command=%u\n",x,a->removed[x],a->defeating[x]);
            continue;
        }
        for (unsigned u=0; u<(1u<<r->commands); u++) if (a->allowed&(1u<<u))
            qf_buf_printf(b,"state=%u command=%u permitted=%llx choose=%u\n",
                          x,u,(unsigned long long)(r->next[x][u]&a->winning),a->choice[x][u]);
    }
}
