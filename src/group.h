#ifndef QUAD_GROUP_H
#define QUAD_GROUP_H

/* The step of a group of stocks (ADR 0009 section 9, a prototype). The
 * method is a port of proto/implicit/lab.py: an implicit step V1 = V0 + h
 * f(V1), with trials of the laws at the state at the end of the step. The
 * world gives a callback that reads the laws at a state, and it moves the
 * amounts that the step gives. Another method can replace this file behind
 * the same interface.
 *
 * Stocks are whole quanta. Each other value is a QgNum: a whole number of 18
 * decimal digits at most (less than 2^62) and a decimal exponent. Each
 * operation rounds toward zero, so a run is bit-exact. No floating point. */

#include <stdbool.h>
#include <stdint.h>

typedef struct { int64_t m; int32_t e; } QgNum;    /* m × 10^e. Not zero: 10^17 <= |m| < 10^18 */

QgNum qg_num(int64_t m, int e);
QgNum qg_add(QgNum a, QgNum b);
QgNum qg_sub(QgNum a, QgNum b);
QgNum qg_mul(QgNum a, QgNum b);
QgNum qg_div(QgNum a, QgNum b);     /* b is not zero */
int   qg_cmp(QgNum a, QgNum b);
QgNum qg_abs(QgNum a);
int64_t qg_round(QgNum a, bool *ok);   /* to the nearest whole number, half to even */

/* What the laws say at a state of the stocks. The callback fills it. */
typedef struct {
    QgNum   *rate;      /* for each flow: quanta of its stock for each second. 0 for a flow that does not move */
    QgNum   *gain;      /* for each flow f and stock j, at [f × n + j]: the change of the rate for one quantum of j */
    QgNum   *width;     /* for each stock: half a quantum of each rate cell on it, in quanta for each second */
    QgNum   *tol;       /* for each stock: the smallest tolerance of its flows, a part of one */
    uint32_t *on;       /* for each stock: the count of the flows on it that move */
} QgLaws;

/* Reads the laws at the stocks q (whole quanta). False if the laws have no
 * state there: a contradiction, or a rate with no bound. */
typedef bool (*QgRead)(void *ctx, const int64_t *q, QgLaws *out);

typedef struct QgStepper QgStepper;

/* A stepper for n stocks and k flows. src and dst: for each flow, the index
 * of its source and of its sink, or -1. tick: the scale of one tick, in
 * seconds (10^tick). NULL without memory. */
QgStepper *qg_new(uint32_t n, uint32_t k, const int32_t *src, const int32_t *dst, int tick);
void       qg_free(QgStepper *s);

/* Drops the step before: after an input, a switch, or a start or an end of an instance. */
void qg_forget(QgStepper *s);

/* One step from the stocks q0, of at most `limit` ticks. *amounts gets the
 * amount of each flow in quanta of its stock, with the carry of each flow.
 * Returns the length of the step in ticks, or 0 if a read at q0 fails. */
int64_t qg_step(QgStepper *s, QgRead read, void *ctx, const int64_t *q0, int64_t limit, int64_t *amounts);

/* Counts for a report: trials, reads of the laws, and steps */
void qg_counts(const QgStepper *s, uint64_t *trials, uint64_t *reads, uint64_t *steps);

#endif
