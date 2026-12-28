#ifndef QUAD_INFER_H
#define QUAD_INFER_H
#include "watch.h"
#include "check.h"
#include "ring.h"

/* A small, explicit semantic profile. No production decimal law is
 * reinterpreted as a modular update. Five possible taps at offsets -2..2. */
enum { RADIUS=2, TAPS=5, DRIVE=TAPS, NEXT, VARS, TERMS=64 };
typedef struct { uint32_t powers, coefficient; } Monomial;
typedef struct { unsigned n; Monomial v[TERMS]; } Polynomial;
typedef struct {
    const char *name;
    const char *error;
    Polynomial step;
    unsigned reads, deps, radius, gain, horizon;
    bool parity, invariant, closed, specialized;
    bool scalar, path;
    unsigned bound; /* Scalar proof, even if the cache is too short. */
    uint32_t sum_scale, sum_drive, sum_bias;
} Law;

Law infer(Front *f, const char *name);
uint32_t law_at(const Law *l,const uint32_t values[TAPS],uint32_t drive);
uint32_t law_eval(const Law *law, const uint32_t *x, unsigned n, unsigned i, Input u);
bool infer_one(const Plan *plan, const char *file, const char *name);
void inference(const Plan *plan, Front *f);
void check_inferred(const Plan *plan, Front *f, const Law *law);
void law_reference(Front *f, const Law *law, Oracle *o, unsigned n, Input u);
#endif
