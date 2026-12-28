#include "authority.h"
#include <inttypes.h>

/* Full observation and choice of the complete successor. The command
 * arrives first. A witness must still accept every later command. */
bool strategy(const Model *m,Strategy *s)
{
    unsigned n=1u<<m->bits;
    *s=(Strategy){.winning=n==64 ? UINT64_MAX:bit(n)-1};
    for (unsigned r=1;;r++) {
        uint64_t left=s->winning,remove=0;
        while (left) {
            unsigned x=take_bit(&left);
            for (unsigned u=0;u<(1u<<m->controls);u++) if (!(m->post[x][u]&s->winning)) {
                remove|=bit(x);
                s->round[x]=r;
                s->obstacle[x]=u;
                break;
            }
        }
        if (!remove) break;
        s->winning&=~remove;
    }
    uint64_t left=s->winning;
    while (left) {
        unsigned x=take_bit(&left);
        for (unsigned u=0;u<(1u<<m->controls);u++)
            s->decision[x][u]=__builtin_ctzll(m->post[x][u]&s->winning);
    }
    return !(m->initial&~s->winning);
}

void explain_strategy(const Model *m,const Strategy *s,FILE *out)
{
    fprintf(out,"authority=%s inputs=all reads=state choose=successor publish=batch\n",m->subject);
    fprintf(out,"seed=%u strategy=%s winning=%u states=%u capacity=%u\n",
            __builtin_ctzll(m->initial),m->initial&s->winning ? "causal":"refused",
            __builtin_popcountll(s->winning),1u<<m->bits,m->capacity);
    for (unsigned i=0;i<m->bits;i++) fprintf(out,"register[%u]=%s\n",i,m->before[i].name);
    for (unsigned i=0;i<m->controls;i++) fprintf(out,"command[%u]=%s\n",i,m->command[i].name);
    for (unsigned i=0;i<m->outputs;i++) fprintf(out,"answer[%u]=%s\n",i,m->observe[i].name);
    for (unsigned x=0;x<(1u<<m->bits);x++) {
        if (s->round[x]) {
            fprintf(out,"state=%u removed=%u defeating-command=%u\n",x,s->round[x],s->obstacle[x]);
            continue;
        }
        for (unsigned u=0;u<(1u<<m->controls);u++)
            fprintf(out,"state=%u command=%u candidates=%016" PRIx64 " choose=%u\n",
                    x,u,m->post[x][u],s->decision[x][u]);
    }
}
