#include "observe/finite.h"

uint64_t qp_universe(const QiRelation *r)
{
    unsigned n = 1u << r->registers;
    return n == 64 ? UINT64_MAX : qp_bit(n)-1;
}

uint64_t qp_answers(const QiRelation *r, uint64_t states, unsigned fields)
{
    uint64_t result = 0;
    states &= qp_universe(r);
    while (states) result |= qp_bit(r->value[qp_first_bit(&states)] & fields);
    return result;
}

static uint64_t filter(const QiRelation *r, uint64_t states, QpBits reading)
{
    if (!reading.known) return states;
    uint64_t result = 0;
    while (states) {
        unsigned x = qp_first_bit(&states);
        if (qp_match(r->sensor[x],reading)) result |= qp_bit(x);
    }
    return result;
}

uint64_t qp_image(const QiRelation *r, uint64_t states, QpEvidence e, uint64_t *work)
{
    /* The continuous control can take a single prebound table load
     * for a known state and command, even for a branching law. */
    if (states && !(states&(states-1)) && e.command.known==(1u<<r->commands)-1) {
        if (work) (*work)++;
        return filter(r,r->next[__builtin_ctzll(states)][e.command.value],e.reading);
    }
    uint64_t result = 0;
    while (states) {
        unsigned x = qp_first_bit(&states);
        for (unsigned u = 0; u < (1u << r->commands); u++) if (qp_match(u,e.command)) {
            result |= r->next[x][u];
            if (work) (*work)++;
        }
    }
    return filter(r,result,e.reading);
}

QwStatus qp_project(const QiRelation *r, uint64_t before, QpEvidence e,
                    uint64_t after, unsigned fields, QpProjection *out)
{
    if (!r || !out || !qp_valid(r,e) || (fields & ~qp_fields(r))) return QW_ETYPE;
    QpProjection result = {0};
    before &= qp_universe(r);
    after = filter(r,after & qp_universe(r),e.reading);
    while (before) {
        unsigned x = qp_first_bit(&before);
        for (unsigned u = 0; u < (1u << r->commands); u++) {
            if (!qp_match(u,e.command)) continue;
            uint64_t ys = r->next[x][u] & after;
            if (!ys) continue;
            result.before |= qp_bit(x);
            result.commands |= qp_bit(u);
            result.after |= ys;
            result.count += __builtin_popcountll(ys);
        }
    }
    result.answers = qp_answers(r,result.after,fields);
    *out = result;
    return QW_OK;
}
