#ifndef QUAD_SCALE_H
#define QUAD_SCALE_H
#include "bench.h"

typedef struct {
    unsigned workers, budget_us, budget_bytes;
    uint64_t compile_ns, parse_ns;
} Scale;
uint64_t monotonic_ns(void);
bool scale(const Model *m,const Proof *p,const Action *actions,size_t count,const Scale *config);
#endif
