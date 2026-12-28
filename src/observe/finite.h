#ifndef QUAD_FINITE_H
#define QUAD_FINITE_H
#include "observe/history.h"
static inline uint64_t qp_bit(unsigned x) { return UINT64_C(1) << x; }
static inline unsigned qp_first_bit(uint64_t *set)
{
    unsigned i = __builtin_ctzll(*set);
    *set &= *set - 1;
    return i;
}
static inline bool qp_match(unsigned value, QpBits given) { return (value & given.known) == given.value; }
static inline unsigned qp_fields(const QiRelation *r) { return (1u << r->outputs) - 1; }

uint64_t qp_image(const QiRelation *r, uint64_t states, QpEvidence e, uint64_t *work);
#endif
