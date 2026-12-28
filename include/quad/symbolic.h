#ifndef QUAD_SYMBOLIC_H
#define QUAD_SYMBOLIC_H
#include "quad/ir.h"

/* A Boolean equation has state bits 0..width-1 and at most one input.
 * The bias bit denotes the constant 1. Each independent choice adds
 * one entire vector to the result, including any correlated outputs. */
enum { QX_WIDTH=60, QX_DRIVE=60, QX_BIAS=61, QX_UNKNOWN=2, QX_NEVER=61 };
typedef struct { uint64_t v[QX_WIDTH]; uint32_t n; } QxSpace;
typedef struct QiAffine {
    const char *name;
    uint32_t owner, width;
    uint64_t column[QX_WIDTH+2], reading, target;
    QxSpace choices;
} QiAffine;

typedef struct {
    uint64_t point;
    QxSpace diff;
    uint64_t step, revision, work;
} QxBelief;

/* All states are possible initially. Use QX_UNKNOWN for an omitted bit.
 * A reading filters the current state, after the step if advance is true.
 * A refusal leaves the old belief intact. Keep the IR alive during use. */
QwStatus qx_begin(const QiAffine *law, QxBelief *out);
QwStatus qx_update(const QiAffine *law, QxBelief *b, bool advance, unsigned command, unsigned reading);
bool qx_contains(const QxBelief *b, uint64_t state);
unsigned qx_target(const QiAffine *law, const QxBelief *b);
/* Assume the indicated evidence at every boundary, including time zero.
 * Return the first sufficient step for all feasible records, or QX_NEVER. */
unsigned qx_horizon(const QiAffine *law, bool commands, bool readings, bool full);

#endif
