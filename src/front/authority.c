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

bool qi_compile_authority(Front *f, QIr *ir, const InstInfo **order)
{
    QiRelation *r=ir->relation;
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
        r->authority=a;
        continue;
bad:
        qf_diag(f,true,in->decls.v[0]->loc,
            "%s: authority requires a singleton prior, one lane, history, state reads, all or set inputs, successor choice and batch publication",in->name);
        return false;
    }
    return true;
}

void qi_authority_text(Buf *b, const QIr *ir)
{
    const QiRelation *r=ir->relation;
    const QiAuthority *a=r->authority;
    if (!a) return;
    qf_buf_printf(b,"authority %s input-mask=%x reads=state choose=successor publish=batch strategy=%s\n",
                  a->name,a->allowed,(a->winning & r->prior) ? "causal" : "refused");
    qf_buf_printf(b,"journal rows=%u corrections=%u\n",r->history,a->corrections);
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
