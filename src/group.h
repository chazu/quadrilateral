#ifndef QUAD_GROUP_H
#define QUAD_GROUP_H

/* The step of a group of stocks (ADR 0027, a prototype). The method is a
 * port of proto/implicit/lab.py: an implicit step V1 = V0 + h f(V1), with
 * trials of the laws at the state at the end of the step. The world gives
 * callbacks that read the laws at a state and over a box of states, and it
 * moves the amounts that the step gives. Another method can replace this
 * file behind the same interface.
 *
 * Stocks are whole quanta. Each other value is a QgNum: a whole number of 18
 * decimal digits at most (less than 2^62) and a decimal exponent. Each
 * operation rounds toward zero, so a run is bit-exact. No floating point. */

#include <stdbool.h>
#include <stddef.h>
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

typedef struct {
    /* Reads the laws at the stocks q (whole quanta). False if the laws have no state there: a contradiction, or
     * a rate with no bound */
    bool (*read)(void *ctx, const int64_t *q, QgLaws *out);
    /* Reads the laws over the box of the stocks lo[i] .. hi[i]: the path of a step. False if a rate or a ratio of
     * a flow that moves has no bound there, or the laws have a contradiction */
    bool (*path)(void *ctx, const int64_t *lo, const int64_t *hi);
    void *ctx;
} QgWorld;

typedef struct QgStepper QgStepper;

/* A stepper for n stocks and k flows. src and dst: for each flow, the index
 * of its source and of its sink, or -1. tick: the scale of one tick, in
 * seconds (10^tick). NULL without memory. */
QgStepper *qg_new(uint32_t n, uint32_t k, const int32_t *src, const int32_t *dst, int tick);
void       qg_free(QgStepper *s);

/* The stock i has a floor: it never goes below `floor` quanta (ADR 0027 section 6) */
void qg_floor(QgStepper *s, uint32_t i, int64_t floor);

/* Drops the step before: after an input, a switch, or a start or an end of an instance. */
void qg_forget(QgStepper *s);

/* One step from the stocks q0, of at most `limit` ticks. *amounts gets the
 * amount of each flow in quanta of its stock, with the carry of each flow.
 * limited[f] is true if the limiter made the flow f smaller in this step: its
 * law does not hold for the step. Returns the length of the step in ticks,
 * or 0 if a read at q0 fails. */
int64_t qg_step(QgStepper *s, const QgWorld *world, const int64_t *q0, int64_t limit, int64_t *amounts, bool *limited);

/* Counts for a report */
typedef struct {
    uint64_t steps, trials, plain, reads, probes, paths;
    uint64_t fail_read;       /* a read of the laws at a trial state failed: a contradiction or a rate with no bound */
    uint64_t fail_solve;      /* the matrix of the step is singular */
    uint64_t fail_agree;      /* the laws at the state do not agree with the step, and a probe did not confirm a gain */
    uint64_t fail_rounds;     /* no state held in the rounds of a trial */
    uint64_t fail_accuracy;   /* a trial held, and the net flow changed by more than the tolerance */
    uint64_t fail_path;       /* a rate or a ratio has no bound over the path of the step */
    uint64_t one_tick;        /* no trial held at one tick: the rates of the start for one tick */
    uint64_t limited;         /* steps in which the limiter made a flow smaller */
    uint64_t at_limit;        /* steps as long as the limit of the world: a stop, or a kernel in C */
} QgStats;
void qg_stats(const QgStepper *s, QgStats *out);

/* The state of a stepper as bytes: the carry of each flow, the net flow of each stock in the step before, the
 * length of that step, and the length of the next trial. qg_save gives the size, and with a buffer of that size
 * the bytes. qg_restore is false if the bytes do not fit. */
size_t qg_save(const QgStepper *s, void *buf, size_t len);
bool   qg_restore(QgStepper *s, const void *buf, size_t len);
uint64_t qg_hash(const QgStepper *s, uint64_t h);

#endif
