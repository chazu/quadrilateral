#ifndef QUAD_PROTOTYPE_BENCH_H
#define QUAD_PROTOTYPE_BENCH_H
#include "engine.h"

typedef struct { Request request; unsigned line; } Action;
bool benchmark(const Model *m,const Proof *p,const Action *actions,size_t count);

#endif
