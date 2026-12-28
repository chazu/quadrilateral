#ifndef QUAD_OBSERVE_WORD_H
#define QUAD_OBSERVE_WORD_H
#include "quad/word.h"
enum { DRIVE=QX_TAPS, NEXT, VARS, WORD_DEPTH=48, WORD_OPS=512 };
static inline unsigned degree(uint32_t powers, unsigned j) { return (powers>>(4*j))&15; }
static inline uint32_t var(unsigned i) { return 1u<<(4*i); }
static inline unsigned wrap(unsigned n, unsigned i, unsigned k)
{
    return (n+i+k-QX_RADIUS)%n;
}
unsigned qx_scalar_bound(const QiWord *law, unsigned width);
uint32_t qx_evaluate(const QiPolynomial *p, const uint32_t *v, int derivative);
typedef struct QxRing QxRing;
QwStatus qx_ring_open(const QiWord *law, const QpOptions *opt, bool verify, QxRing **out);
void qx_ring_close(QxRing *r);
QwStatus qx_ring_apply(QxRing *r, const QxRequest *q, QxFrame *frame);
#endif
