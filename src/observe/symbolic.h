#ifndef QUAD_OBSERVE_SYMBOLIC_H
#define QUAD_OBSERVE_SYMBOLIC_H
#include "quad/symbolic.h"

typedef struct { uint64_t old, noise, y; unsigned rhs; } QxEquation;
typedef struct { unsigned n; QxEquation row[QX_WIDTH]; } QxDual;

/* An independent equation solver for verification. Initialize to zero. */
QwStatus qx_eliminate(QxDual *d, const QiAffine *law, bool step, unsigned command, unsigned reading);
bool qx_verify(QxDual *d, const QiAffine *law, bool step, unsigned command, unsigned reading,
               const QxBelief *result, QwStatus status);
#endif
