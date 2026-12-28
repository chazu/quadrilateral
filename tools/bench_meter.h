#ifndef QUAD_BENCH_METER_H
#define QUAD_BENCH_METER_H
#include <stdlib.h>

/* Only the separate accounting build redirects observer allocations. */
void *meter_malloc(size_t n);
void *meter_calloc(size_t n, size_t size);
void meter_free(void *p);
size_t meter_live(void);
size_t meter_peak(void);
void meter_reset(void);
#ifdef QUAD_METER_ALLOCATIONS
#define malloc(n) meter_malloc(n)
#define calloc(n,s) meter_calloc(n,s)
#define free(p) meter_free(p)
#endif
#endif
