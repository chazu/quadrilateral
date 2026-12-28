#include "quad/fidelity.h"
#include "observe/finite.h"
#include <stdlib.h>
#include <string.h>

static bool valid(const QiRelation *r, const QpSchedule *s)
{
    if (!r || !s || !r->total || !r->deterministic || s->command>=r->commands ||
        !s->allowed || s->allowed>3 || !s->dwell || s->dwell>8 || s->keep>=(1u<<r->registers)) return false;
    for (unsigned i=0; i<2; i++) for (unsigned x=0; x<(1u<<r->registers); x++)
        if (s->map[i][x]>=(1u<<r->registers)) return false;
    return true;
}

/* Age zero denotes the first step of a run. The last age saturates. */
static unsigned phase(const QpSchedule *s, unsigned old, unsigned mode)
{
    if (!(s->allowed&(1u<<mode))) return QI_NONE;
    unsigned age=old%s->dwell;
    if (old/s->dwell!=mode)
        return age+1==s->dwell ? mode*s->dwell : QI_NONE;
    return old+(age+1<s->dwell);
}

static unsigned advance(const QiRelation *r, const QpSchedule *s, unsigned index, unsigned u)
{
    unsigned n=1u<<r->registers, p=index/n, x=index%n, mode=(u>>s->command)&1;
    unsigned to=phase(s,p,mode);
    if (to==QI_NONE) return QI_NONE;
    if (p/s->dwell!=mode) x=s->map[mode][x];
    return to*n+__builtin_ctzll(r->next[x][u]);
}

QwStatus qp_schedule_bound(const QiRelation *r, const QpSchedule *s, uint32_t *depth)
{
    if (!depth || !valid(r,s)) return QW_ETYPE;
    *depth=QP_UNKNOWN;
    if (!r->proof_budget) return QW_OK;
    unsigned n=1u<<r->registers,N=2*s->dwell*n, inputs=1u<<r->commands;
    uint8_t *pairs=malloc(N*N), *next=malloc(N*N);
    uint32_t *post=malloc(N*inputs*sizeof *post);
    if (!pairs || !next || !post) { free(pairs); free(next); free(post); return QW_ENOMEM; }
    for (unsigned i=0; i<N; i++) {
        for (unsigned j=0; j<N; j++) pairs[i*N+j]=
            (s->allowed&(1u<<(i/n/s->dwell))) && (s->allowed&(1u<<(j/n/s->dwell)));
        for (unsigned u=0; u<inputs; u++) post[i*inputs+u]=advance(r,s,i,u);
    }
    /* Filter by the retained code only at the final boundary. Different
     * hidden mode sequences must remain possible on the two paths. */
    uint64_t budget=UINT64_C(64000000);
    for (unsigned h=0;;h++) {
        memset(next,0,N*N);
        bool ambiguity=false;
        for (unsigned i=0; i<N; i++) for (unsigned j=0; j<N; j++) if (pairs[i*N+j]) {
            unsigned x=i%n,y=j%n;
            if (x!=y && !((x^y)&s->keep)) ambiguity=true;
            if (budget<inputs) goto done;
            budget-=inputs;
            for (unsigned u=0; u<inputs; u++) {
                unsigned a=post[i*inputs+u], b=post[j*inputs+u];
                if (a==QI_NONE) continue;
                if (b!=QI_NONE) next[a*N+b]=1;
                if (!s->recorded) {
                    b=post[j*inputs+(u^(1u<<s->command))];
                    if (b!=QI_NONE) next[a*N+b]=1;
                }
            }
        }
        if (!ambiguity) { *depth=h; break; }
        if (!memcmp(next,pairs,N*N)) { *depth=QP_PERSISTENT; break; }
        uint8_t *swap=pairs; pairs=next; next=swap;
    }
done:
    free(post); free(pairs); free(next);
    return QW_OK;
}

QwStatus qp_schedule_image(const QiRelation *r, const QpSchedule *s, QpBits endpoint,
                           const QpBits *commands, size_t count, uint64_t *states)
{
    if (!states || !valid(r,s) || (count && !commands) || endpoint.known!=s->keep ||
        (endpoint.value & ~endpoint.known)) return QW_ETYPE;
    unsigned n=1u<<r->registers, phases=2*s->dwell, inputs=1u<<r->commands;
    uint64_t sets[16]={0};
    for (unsigned j=0; j<phases; j++) if (s->allowed&(1u<<(j/s->dwell))) sets[j]=qp_universe(r);
    for (size_t i=0; i<count; i++) {
        QpBits command=commands[i];
        unsigned need=(inputs-1) & ~(s->recorded ? 0 : (1u<<s->command));
        if (command.known!=need || (command.value&~need)) return QW_ETYPE;
        uint64_t after[16]={0};
        for (unsigned j=0; j<phases; j++) while (sets[j]) {
            unsigned x=qp_first_bit(sets+j);
            for (unsigned u=0; u<inputs; u++) if (qp_match(u,command)) {
                unsigned y=advance(r,s,j*n+x,u);
                if (y!=QI_NONE) after[y/n]|=qp_bit(y%n);
            }
        }
        memcpy(sets,after,sizeof sets);
    }
    *states=0;
    for (unsigned j=0; j<phases; j++) while (sets[j]) {
        unsigned x=qp_first_bit(sets+j);
        if (qp_match(x,endpoint)) *states|=qp_bit(x);
    }
    return *states ? QW_OK : QW_ECONTRADICTION;
}
