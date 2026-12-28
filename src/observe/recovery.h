#ifndef QUAD_RECOVERY_H
#define QUAD_RECOVERY_H
#include "observe/finite.h"

/* Index zero denotes an impossible prefix. Index one is the prior.
 * The larger alphabet includes every pattern of missing bits. */
typedef struct QpAutomaton {
    unsigned n, letters, full;
    uint64_t *sets, *answers;
    uint16_t *parent, *via, *next, *equiv;
    QpEvidence *symbols;
} QpAutomaton;

static inline uint16_t qp_transition(const QpAutomaton *a, unsigned node, unsigned symbol)
{
    return a->next[node*a->letters+symbol];
}
static inline bool qp_complete(const QiRelation *r, QpEvidence e)
{
    return e.command.known == (1u<<r->commands)-1 && e.reading.known == (1u<<r->readings)-1;
}
#endif
