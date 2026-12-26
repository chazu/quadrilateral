#ifndef QUAD_RING_H
#define QUAD_RING_H

#include <stdint.h>
#include <stdbool.h>
enum { H=32 };
typedef struct { uint32_t a,b; } Input;
typedef struct { uint32_t *x, *y; } Oracle;
void ring_reference(Oracle *o, unsigned n, unsigned g, Input u, bool leak);

static inline uint32_t update(uint32_t l, uint32_t x, uint32_t r, unsigned g, Input u, unsigned i)
{
    return g*x*(1u+l-r)+u.a*(i+1)+u.b;
}

static inline uint32_t draw(uint32_t *seed)
{
    *seed=*seed*1664525u+1013904223u;
    return *seed ^ (*seed>>16);
}

static inline Input command(uint32_t *seed)
{
    uint32_t a=draw(seed);
    return (Input){a,draw(seed)};
}
#endif
