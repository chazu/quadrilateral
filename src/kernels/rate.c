#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kmath.h"
#include "quad/kernels.h"
#include "quad/quantity.h"

/* native.rate (see quad/kernels.h, docs/adr/0020). Integer arithmetic only. */

/* A gain of a loop: the slot of the gain, on the stock `row` for the stock
 * `column`. minus: the flow takes from the stock `row`. */
typedef struct { uint32_t slot, row, column; bool minus; } LoopGain;

/* A loop of stocks that this kernel owns: `ngain` gains from `gain0` in
 * Gen.lgains, `nrate` rates from `rate0` in Gen.lrates, `nsize` size rules
 * from `size0` in Gen.sizes, `ntol` tolerances from `tol0` in Gen.ltols, and
 * `n` stocks. The gains of the stock s of the loop are Gen.at[Gen.at0[s0 +
 * s] .. Gen.at0[s0 + s + 1]], as numbers from gain0 (see balance). */
typedef struct { uint32_t gain0, ngain, rate0, nrate, size0, nsize, tol0, ntol, n, s0; } Loop;

/* The size rule for one stock of a loop: the slot with the value of the
 * stock, the slot with the net flow on it, and `nmine` transfers of this
 * kernel on the stock from `mine0` in Gen.mines. */
typedef struct { uint32_t row, level, net, mine0, nmine; } Size;

/* A transfer of this kernel on the stock of a size rule. minus: it takes
 * from the stock. */
typedef struct { uint32_t transfer; bool minus; } Mine;

typedef struct {
    QkKernel        k;          /* first, so that a QkKernel pointer is a Gen pointer */
    QkSlot         *slots;
    QkTransfer     *transfers;
    QkRateTransfer *uses;
    Loop           *loops;      /* the loops that the kernel owns (ADR 0025) */
    uint32_t        nloops;
    LoopGain       *lgains;     /* the gains of the loops, in the order of the loops */
    uint32_t        nlgains;
    uint32_t       *lrates;     /* the rate slots of the loops, in the order of the loops */
    Size           *sizes;      /* the size rules of the loops, in the order of the loops */
    uint32_t        nsizes;
    Mine           *mines;      /* the transfers of the kernel on the stocks of the size rules, in their order */
    uint32_t       *ltols;      /* the tolerance slots of the loops, in the order of the loops */
    uint32_t        most;       /* the largest count of stocks of a loop */
    uint32_t       *at0, *at;   /* the gains of each stock of each loop (see Loop) */
    uint32_t       *own0;       /* for each transfer: its first gain in `own`. One more entry for the end */
    uint32_t       *own;        /* the gain slots of the flows of the kernel, in the order of the transfers */
    bool           *guarded;    /* for each transfer: the gains are its guard. NULL: no transfer */
    char           *names;
} Gen;

/* What the kernel keeps for one transfer. rate: the flow at the last time
 * that the kernel saw it change: the rate, or for a flow of a reaction the
 * rate times the ratio divided by 2^shift (quad-hqx). since: that time.
 * sign: the direction of that change. turns: how many of the last changes
 * turned the direction, one after the other, with no change that is noise
 * between them. cap: the longest step, or 0 for no limit. carry: the part of
 * the amount that is smaller than one quantum of the stock, in units of one
 * quantum of the rate for one tick. shift is 0 for a flow with no ratio, and
 * it uses bytes that were padding: the size of Flow does not change. */
typedef struct {
    bool    have;
    int8_t  sign;
    uint8_t turns;
    uint8_t shift;
    int64_t rate, since, cap;
    int64_t carry_hi;
    uint64_t carry_lo;
} Flow;

_Static_assert(sizeof(Flow) == 48, "the saved state of a transfer keeps its size");

/* A gain of a loop as the kernel reads it: the size (the larger end of its
 * range) and the signed middle, in quanta of the slot, with the scale of the
 * slot. lg is the decimal place of the first digit of the size: the size is
 * about 10^lg per second. A gain of zero or with no bound has lg = LG_NONE. */
typedef struct { uint64_t size; int64_t mid; int scale, lg; } Raw;
enum { LG_NONE = -100000 };

/* x, y, size, mid, raw and p are scratch for the limit of a loop. They are
 * not state: predict writes them before it reads them. net is state: for
 * each size rule, the sign of the middle of the net flow on its stock at the
 * start of the last step (see size_step). Advance writes it, and the snapshot
 * keeps it after the flows. */
struct QkInstance {
    const QkHost *host;
    const Gen    *g;
    km_u128      *x, *y;        /* one part for each stock of the largest loop */
    km_i128      *size, *mid;   /* for each gain of a loop: its size and its signed value, in the unit of the sums */
    Raw          *raw;          /* for each gain of a loop: its value as the kernel reads it */
    int          *p;            /* the exponent of each stock of the largest loop (see balance) */
    int8_t       *net;          /* for each size rule: -1, 0 or 1 */
    Flow          flow[];
};

static km_i128 carry_get(const Flow *f) { return (km_i128) (((km_u128) (uint64_t) f->carry_hi << 64) | f->carry_lo); }

static void carry_set(Flow *f, km_i128 v)
{
    f->carry_hi = (int64_t) (v >> 64);
    f->carry_lo = (uint64_t) v;
}

static void destroy(QkInstance *inst)
{
    free(inst->x);
    free(inst->y);
    free(inst->size);
    free(inst->mid);
    free(inst->raw);
    free(inst->p);
    free(inst->net);
    free(inst);
}

static QkResult create(const QkKernel *self, const QkHost *host, QkCall *call, QkInstance **out)
{
    (void) call;
    const Gen *g = (const Gen *) self;
    QkInstance *inst = calloc(1, sizeof *inst + (g->k.ntransfers ? g->k.ntransfers : 1) * sizeof(Flow));
    if (!inst) return QK_ERROR;
    inst->x = calloc(g->most ? g->most : 1, sizeof *inst->x);
    inst->y = calloc(g->most ? g->most : 1, sizeof *inst->y);
    inst->size = calloc(g->nlgains ? g->nlgains : 1, sizeof *inst->size);
    inst->mid = calloc(g->nlgains ? g->nlgains : 1, sizeof *inst->mid);
    inst->raw = calloc(g->nlgains ? g->nlgains : 1, sizeof *inst->raw);
    inst->p = calloc(g->most ? g->most : 1, sizeof *inst->p);
    inst->net = calloc(g->nsizes ? g->nsizes : 1, sizeof *inst->net);
    if (!inst->x || !inst->y || !inst->size || !inst->mid || !inst->raw || !inst->p || !inst->net) {
        destroy(inst);
        return QK_ERROR;
    }
    inst->host = host;
    inst->g = g;
    *out = inst;
    return QK_OK;
}

/* The value of a slot of a transfer now: the middle of its range. False with
 * a message for the host if the range has no bound. what: "rate" or "ratio". */
static bool slot_now(QkInstance *inst, QkCall *call, uint32_t t, uint32_t slot, const char *what, int64_t *out)
{
    const Gen *g = inst->g;
    QInterval v = inst->host->read(call, slot);
    if (v.lo == Q_NINF || v.hi == Q_INF) {
        char msg[200];
        snprintf(msg, sizeof msg, "the %s of the interaction %s has no bound: a law or a value must give it", what,
                 g->transfers[t].name);
        inst->host->log(call, msg);
        return false;
    }
    *out = km_mid(v);
    return true;
}

static bool rate_now(QkInstance *inst, QkCall *call, uint32_t t, int64_t *out)
{
    return slot_now(inst, call, t, inst->g->uses[t].rate, "rate", out);
}

/* An amount that the kernel cannot compute or that the stock cannot take:
 * a message for the host, and the error. */
static QkResult too_large(QkInstance *inst, QkCall *call, uint32_t t)
{
    char msg[200];
    snprintf(msg, sizeof msg, "the amount of the interaction %s in one step is too large for the arithmetic of the kernel",
             inst->g->transfers[t].name);
    inst->host->log(call, msg);
    return QK_ERROR;
}

static int64_t abs64(int64_t v) { return v < 0 ? -v : v; }

/* True if one tick at a flow of m × 10^e quanta of the stock for each tick
 * moves one quantum of the stock at least */
static bool tick_moves(km_i128 m, int e)
{
    if (m <= 0) return false;
    if (e >= 0) return true;
    return -e <= 36 && m >= km_pow10(-e);
}

/* The state of the stall of quad-nlg, for a range [lo, hi] of a flow in
 * quanta of the stock for each tick times 10^-e. Two facts make it:
 *
 * - Zero is one end of the range. A product of the stock that is smaller than
 *   one quantum of its inner value rounds out to [0, q] or [-q, 0], so near
 *   an empty tank a leak has the range [0, 10^-9] m^3/s on one side of zero
 *   and [-10^-9, 0] on the other. A range from an inequality or from an input
 *   has zero inside it, or not at all: such a range is real, and the rules
 *   take it as it is (quad-xn6).
 * - One tick at the larger end of the range moves one quantum of the stock
 *   at least. The kernel moves the middle of the range, so the stock then
 *   jumps over zero at each tick and the middle turns its sign with no end.
 *   With less than one quantum for each tick, the carry takes the stock to
 *   exactly zero, the rate is exactly zero, and the flow stops: nothing
 *   stalls, and the rules act as they do elsewhere. */
static bool stall_state(km_i128 lo, km_i128 hi, int e)
{
    if (!(lo == 0 && hi > 0) && !(hi == 0 && lo < 0)) return false;
    return tick_moves(km_abs(lo) > km_abs(hi) ? km_abs(lo) : km_abs(hi), e);
}

static int sign_of(km_i128 v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }

/* True if the middle of a range turned its sign from `old` to `now`. Zero has
 * no sign. In the stall the stock jumps over zero, so the middle of its flows
 * turns at each look. In a real range with zero at one end the middle keeps
 * its sign while the stock keeps its sign (quad-eso). */
static bool turned(km_i128 now, km_i128 old) { return sign_of(now) * sign_of(old) < 0; }

/* True if the change from `old` to `r` of the flow of the transfer t is no
 * change: in the state of the stall (see stall_state), a change that turns
 * the sign of the middle (see turned) and that is not wider than the range is
 * the turn of its middle around zero. As a real change, that turn made each
 * step one tick, with no end (quad-nlg). In each other state each change
 * counts: hunt7/oneside.quad has the real range [0, V / 100 s] from two
 * inequalities, and without the turn each of its changes was no change and
 * the step doubled (quad-eso). The reference `old` is the flow that the kernel
 * kept, and a change that is no change does not replace it. The kernel needs
 * only the scale of the stock for this, so a kernel with a LINK stock has it
 * also. */
static bool rounding(QkInstance *inst, QkCall *call, uint32_t t, int64_t r, int64_t old, int shift)
{
    const Gen *g = inst->g;
    if (!turned(r, old)) return false;
    const QInterval v = inst->host->read(call, g->uses[t].rate);
    if (v.lo == Q_NINF || v.hi == Q_INF) return false;
    km_i128 lo = v.lo, hi = v.hi;
    if (g->uses[t].ratio != QK_NONE) {
        /* the range of the flow: the products of the ends of the ranges of the rate and the ratio */
        const QInterval q = inst->host->read(call, g->uses[t].ratio);
        if (v.lo == Q_NINF || v.hi == Q_INF || q.lo == Q_NINF || q.hi == Q_INF) return false;
        const km_i128 p[4] = { (km_i128) v.lo * q.lo, (km_i128) v.lo * q.hi, (km_i128) v.hi * q.lo, (km_i128) v.hi * q.hi };
        lo = hi = p[0];
        for (int i = 1; i < 4; i++) {
            if (p[i] < lo) lo = p[i];
            if (p[i] > hi) hi = p[i];
        }
        lo /= (km_i128) 1 << shift;
        hi /= (km_i128) 1 << shift;
    }
    if (km_abs((km_i128) r - old) > hi - lo || shift > 60) return false;
    /* the flow in quanta of the stock for each tick: (range × 2^shift) × 10^e */
    const QkTransfer *tr = &g->transfers[t];
    int e = g->slots[g->uses[t].rate].scale + inst->host->tick_scale(call) - g->slots[tr->from != QK_NONE ? tr->from : tr->to].scale;
    if (g->uses[t].ratio != QK_NONE) e += g->slots[g->uses[t].ratio].scale;
    if (km_abs(lo) > KM_I128_MAX >> 61 || km_abs(hi) > KM_I128_MAX >> 61) return false;
    return stall_state(lo * ((km_i128) 1 << shift), hi * ((km_i128) 1 << shift), e);
}

/* The flow of the transfer t now, in the units of Flow.rate (see Flow): in
 * *v, with the shift in *shift, and the ratio in *ratio (0 for a flow with
 * no ratio). The shift is that of f, or larger if the product does not fit
 * 2^62 with it. False with a message for the host if a range has no bound. */
static bool flow_now(QkInstance *inst, QkCall *call, uint32_t t, const Flow *f, int64_t *v, int *shift, int64_t *ratio)
{
    int64_t r;
    *shift = f->have ? f->shift : 0;
    *ratio = 0;
    if (!rate_now(inst, call, t, &r)) return false;
    if (inst->g->uses[t].ratio == QK_NONE) {
        *v = r;
        return true;
    }
    if (!slot_now(inst, call, t, inst->g->uses[t].ratio, "ratio", ratio)) return false;
    km_i128 p = (km_i128) r * *ratio;
    while (*shift < 64 && km_abs(p / ((km_i128) 1 << *shift)) > ((km_i128) 1 << 62)) (*shift)++;
    *v = (int64_t) (p / ((km_i128) 1 << *shift));
    return true;
}

/* The flow that the kernel kept for f, in the units of the shift `shift` */
static int64_t flow_kept(const Flow *f, int shift)
{
    return shift > f->shift ? (int64_t) ((km_i128) f->rate / ((km_i128) 1 << (shift - f->shift))) : f->rate;
}

static bool moves_stock(QkInstance *inst, QkCall *call, uint32_t t, km_i128 diff, int64_t span);

/* moves_stock for a change `diff` of the flow of t (see Flow). For a flow of
 * a reaction the change of the rate is diff × 2^shift / ratio: the stock with
 * the largest quanta of the reaction still decides. A ratio of zero now: the
 * flow ended, and that moves the stock. */
static bool flow_moves(QkInstance *inst, QkCall *call, uint32_t t, km_i128 diff, int shift, int64_t ratio, int64_t span)
{
    if (inst->g->uses[t].ratio == QK_NONE) return moves_stock(inst, call, t, diff, span);
    if (!ratio || shift > 60) return diff != 0;
    return moves_stock(inst, call, t, diff * ((km_i128) 1 << shift) / ratio, span);
}

/* --- noise: a change of a rate that is not a turn (ADR 0020 section 5) --- */

/* A stock and each cell of a law have quanta, so a rate that goes in one
 * direction has small steps up and down also. Such a step is noise, and a
 * swing of a stock around a balance is not. The kernel tells them apart by
 * what the change moves: over the span, the new rate moves at least MOVES
 * quanta of the stock more or less than the old rate. The measure is the
 * stock, and not the size of the rate: a rate can be large while the part
 * of it that follows the stock is small. */
enum { MOVES = 2 };

/* True if the change `diff` of the rate of the transfer t moves MOVES quanta
 * of the stock of t in `span` ticks. The amount is |diff| × span × 10^e
 * quanta, and for a flow of a reaction also times its ratio. An amount that
 * does not fit the arithmetic is large, so it moves the stock. */
static bool moves_one(QkInstance *inst, QkCall *call, uint32_t t, km_i128 diff, int64_t span)
{
    const QkHost *h = inst->host;
    const Gen *g = inst->g;
    const QkTransfer *tr = &g->transfers[t];
    int e = g->slots[g->uses[t].rate].scale + h->tick_scale(call) - g->slots[tr->from != QK_NONE ? tr->from : tr->to].scale;
    km_i128 n = km_abs(diff);
    if (span < 1) span = 1;
    if (n == 0) return false;
    if (n > KM_I128_MAX / span) return true;
    n *= span;
    if (g->uses[t].ratio != QK_NONE) {
        QInterval v = h->read(call, g->uses[t].ratio);
        if (v.lo == Q_NINF || v.hi == Q_INF) return true;      /* advance reports a ratio with no bound */
        km_i128 ratio = km_abs((km_i128) km_mid(v));
        if (ratio == 0) return false;
        if (n > KM_I128_MAX / ratio) return true;
        n *= ratio;
        e += g->slots[g->uses[t].ratio].scale;
    }
    if (e >= 0) return e > 18 || n >= (MOVES + km_pow10(e) - 1) / km_pow10(e);
    if (-e > 36) return false;
    return n / km_pow10(-e) >= MOVES;
}

/* The flows that read one rate cell can move several stocks, as the flows of
 * a reaction do. A change of the rate matters only if it moves each of those
 * stocks, so the stock with the largest quanta decides. The reason: one
 * quantum of a coarse stock, such as a mass in milligrams, changes the rate
 * a little, and that change is many quanta of a fine stock, such as an
 * energy in joules. It is still the noise of the coarse stock. */
static bool moves_stock(QkInstance *inst, QkCall *call, uint32_t t, km_i128 diff, int64_t span)
{
    const Gen *g = inst->g;
    for (uint32_t u = 0; u < g->k.ntransfers; u++)
        if (g->uses[u].rate == g->uses[t].rate && !moves_one(inst, call, u, diff, span)) return false;
    return true;
}

/* --- the limit of the loops of stocks (ADR 0024, ADR 0025) --- */

/* One per tick, in the unit of the gains below: 10^-18 per tick. A gain and
 * a bound stop at GAIN_MOST. The step is one tick then, and no product is
 * too large for the arithmetic. */
#define GAIN_ONE  ((km_i128) 1000000000 * 1000000000)
#define GAIN_MOST (4 * GAIN_ONE)

/* Reads the gain of a slot with its own scale (see Raw). A gain with no
 * bound is zero here: the kernel of its flow watches that flow. */
static void gain_read(QkInstance *inst, QkCall *call, uint32_t slot, Raw *r)
{
    QInterval v = inst->host->read(call, slot);
    *r = (Raw) { 0, 0, inst->g->slots[slot].scale, LG_NONE };
    if (v.lo == Q_NINF || v.hi == Q_INF) return;
    uint64_t lo = v.lo < 0 ? 0 - (uint64_t) v.lo : (uint64_t) v.lo, hi = v.hi < 0 ? 0 - (uint64_t) v.hi : (uint64_t) v.hi;
    r->size = lo > hi ? lo : hi;
    r->mid = km_mid(v);
    if (r->size) {
        r->lg = r->scale;
        for (uint64_t a = r->size; a >= 10; a /= 10) r->lg++;
    }
}

/* The value a × 10^e in units of 10^-18 per tick, rounded up: a value below
 * one unit is one unit. True if the value is above GAIN_MOST: then *out is
 * GAIN_MOST. No path makes a value smaller than it is. */
static bool gain_units(uint64_t a, int e, km_i128 *out)
{
    *out = 0;
    if (a == 0) return false;
    if (e >= 0) {
        if (e > 18 || (km_i128) a > GAIN_MOST / km_pow10(e)) {
            *out = GAIN_MOST;
            return true;
        }
        *out = (km_i128) a * km_pow10(e);
        return false;
    }
    *out = -e > 36 ? 1 : ((km_i128) a + km_pow10(-e) - 1) / km_pow10(-e);
    return false;
}

/* The balance of the gains of a loop (quad-sab). A gain on the stock i for
 * the stock j has the sizes of the stocks in it, or any scale that content
 * in C gives. So the gains of one loop can differ by many powers of ten: a
 * gain of 10^8 per second can have a partner of 10^-16 per second. In the
 * fixed unit of the sums, the large one is above GAIN_MOST and the small one
 * rounds up to one unit, and the bound is wrong.
 *
 * So the kernel takes an exponent p for each stock, and it reads the gain on
 * i for j as its value times 10^(p_j - p_i). That is the matrix D^-1 M D for
 * the diagonal D with the parts 10^p, so the eigenvalues, the trace and the
 * determinant do not change. p comes from the values at each predict, and
 * not from the scales of the slots. Each stock gets the p that makes its
 * largest gain for another stock and the largest gain of another stock for
 * it of like size, in powers of ten. For two stocks that makes the two cross
 * gains equal in one round. For more stocks the kernel repeats the rounds
 * until no p changes, at most balance_rounds times. A balance that is not
 * complete makes the bound less close, or the step one tick (see
 * loops_step). It never makes the bound too small. */
/* The limit of the rounds of the balance for a loop of n stocks: 2 n + 8.
 * Each round goes over the stocks in their order. A change of an exponent
 * goes along a chain with that order in one round, and against it by one
 * stock in each round, so it crosses a chain of n stocks and comes back in 2 n
 * rounds at most. A ring is no longer than a chain of n, and in a star each
 * stock is next to the center. The 8 more rounds are for the last places of
 * the rounding (quad-14k). The balance stops at the first round that changes
 * no exponent, so most loops take few rounds. */
static int balance_rounds(uint32_t n) { return n > (uint32_t) (INT32_MAX - 8) / 2 ? INT32_MAX : (int) (2 * n + 8); }

static void balance(QkInstance *inst, const Loop *lp)
{
    const Gen *g = inst->g;
    const LoopGain *gains = &g->lgains[lp->gain0];
    const Raw *raw = &inst->raw[lp->gain0];
    int *p = inst->p;
    memset(p, 0, lp->n * sizeof *p);
    if (lp->n < 2) return;
    const int rounds = balance_rounds(lp->n);
    for (int round = 0; round < rounds; round++) {
        bool changed = false;
        for (uint32_t s = 0; s < lp->n; s++) {
            int out = LG_NONE, in = LG_NONE;          /* the largest gain of s for another stock, and of another stock for s */
            for (uint32_t x = g->at0[lp->s0 + s]; x < g->at0[lp->s0 + s + 1]; x++) {
                const LoopGain *e = &gains[g->at[x]];
                const int lg = raw[g->at[x]].lg;
                if (e->row == e->column || lg == LG_NONE) continue;
                if (e->row == s && lg + p[e->column] > out) out = lg + p[e->column];
                if (e->column == s && lg - p[e->row] > in) in = lg - p[e->row];
            }
            if (out == LG_NONE || in == LG_NONE) continue;
            const int ps = (out - in) / 2;            /* then out - p_s and in + p_s differ by one place at most */
            if (ps != p[s]) {
                p[s] = ps;
                changed = true;
            }
        }
        if (!changed) break;
    }
}

/* Half of the time constant for a bound in units of 10^-18 per tick: a count
 * of ticks, or QK_NO_TIME for the bound zero. */
static int64_t gain_step(km_i128 bound)
{
    if (bound <= 0) return QK_NO_TIME;
    km_i128 limit = GAIN_ONE / (2 * bound);
    return limit < 1 ? 1 : limit >= QK_NO_TIME ? QK_NO_TIME - 1 : (int64_t) limit;
}

/* The power iteration stops after ROUNDS rounds. Each round makes the error
 * of the vector smaller by the factor (|second eigenvalue| + s) / (largest
 * eigenvalue + s). For a ring of three equal pipes that factor is 5/8, and a
 * start that is wrong by the ratio 10^7 of the sizes of two stocks needs
 * about 45 rounds to come within 1 %. A loop with fewer rounds still has a
 * valid bound: the best upper limit so far. */
enum { ROUNDS = 64, X_BITS = 40 };

static int bits(km_u128 v)
{
    int n = 0;
    while (v) {
        v >>= 1;
        n++;
    }
    return n;
}

/* An upper limit for the largest size of an eigenvalue of the matrix M of the
 * loop, in units of 10^-18 per tick. M has the sum of the sizes of the gains
 * of each row and column (inst->size, written by predict). The bound of
 * Collatz and Wielandt: for each vector x with positive parts, the largest
 * of (M x)_i / x_i is an upper limit for the largest eigenvalue of M, and
 * the smallest is a lower limit. The size of an eigenvalue of the signed
 * matrix is not above the largest eigenvalue of M.
 *
 * The kernel starts with x = 1, which gives the largest row sum, and makes x
 * better with a power iteration: x = M x + s × x, with s the lower limit of
 * the round. The term s × x stops a swing of x between two vectors, which
 * occurs for a matrix with zeros on the diagonal (a pair). Each quotient is
 * rounded up, so each upper limit is valid also for a vector that is not
 * the best one. The sizes of the stocks are in the gains already, and the
 * balance takes them out again. Both scale the matrix as D^-1 M D for a
 * diagonal D, and so they do not change its eigenvalues. */
static km_i128 loop_bound(QkInstance *inst, const Loop *lp)
{
    const LoopGain *gains = &inst->g->lgains[lp->gain0];
    const km_i128 *size = &inst->size[lp->gain0];
    if (lp->n == 1) {
        km_i128 sum = 0;
        for (uint32_t i = 0; i < lp->ngain; i++) sum = sum + size[i] > GAIN_MOST ? GAIN_MOST : sum + size[i];
        return sum;
    }
    km_u128 *x = inst->x, *y = inst->y, best = ~(km_u128) 0;
    for (uint32_t i = 0; i < lp->n; i++) x[i] = 1;
    for (int round = 0; round < ROUNDS; round++) {
        /* M x, exact: a size is below 2^62 and a part of x is below 2^41 */
        memset(y, 0, lp->n * sizeof *y);
        for (uint32_t i = 0; i < lp->ngain; i++) y[gains[i].row] += (km_u128) size[i] * x[gains[i].column];
        km_u128 upper = 0, lower = ~(km_u128) 0;
        for (uint32_t i = 0; i < lp->n; i++) {
            km_u128 up = (y[i] + x[i] - 1) / x[i], down = y[i] / x[i];
            if (up > upper) upper = up;
            if (down < lower) lower = down;
        }
        if (upper < best) best = upper;
        if (best - lower <= lower / 100) break;                 /* the two limits agree within 1 % */
        /* s × x_i is at most y_i, because s is the smallest quotient */
        km_u128 most = 0;
        for (uint32_t i = 0; i < lp->n; i++) {
            x[i] = y[i] + lower * x[i];
            if (x[i] > most) most = x[i];
        }
        int shift = bits(most) > X_BITS ? bits(most) - X_BITS : 0;
        for (uint32_t i = 0; i < lp->n; i++) {
            x[i] >>= shift;
            if (x[i] < 1) x[i] = 1;
        }
    }
    return best > (km_u128) GAIN_MOST ? GAIN_MOST : (km_i128) best;
}

/* The root of v, rounded up. */
static km_u128 root_up(km_u128 v)
{
    if (v == 0) return 0;
    km_u128 x = (km_u128) 1 << ((bits(v) + 1) / 2), y;      /* x is not below the root */
    while ((y = (x + v / x) / 2) < x) x = y;                 /* Newton: x falls to the root, rounded down */
    return x * x < v ? x + 1 : x;
}

/* The smallest tolerance of the flows of a loop, in units of 10^-9
 * (quad-x50). The compiler gives the owner the tolerance of each flow on the
 * loop, also of the flows of other kernels (QK_GAIN_TOL). A tolerance slot
 * can have any scale: the value rounds down to units of 10^-9, so the floor
 * is not too long. A loop with no such entry takes the smallest tolerance of
 * the transfers of the kernel, as content in C gave before. */
static int64_t least_tolerance(QkInstance *inst, QkCall *call, const Loop *lp)
{
    const Gen *g = inst->g;
    int64_t least = 1000000000;
    for (uint32_t i = 0; i < lp->ntol; i++) {
        const uint32_t slot = g->ltols[lp->tol0 + i];
        const int64_t v = inst->host->read(call, slot).lo;
        const int e = g->slots[slot].scale + 9;
        int64_t tol = v;
        if (v <= 0) tol = 0;
        else if (e > 0) tol = e > 9 || v > least / km_pow10(e) ? least : v * (int64_t) km_pow10(e);
        else if (e < 0) tol = -e > 18 ? 0 : v / (int64_t) km_pow10(-e);
        if (tol < least) least = tol;
    }
    for (uint32_t t = 0; !lp->ntol && t < g->k.ntransfers; t++) {
        int64_t tol = inst->host->read(call, g->uses[t].tolerance).lo;
        if (tol < least) least = tol;
    }
    return least < 1 ? 1 : least;
}

/* A loop of two stocks that swings. J has the signed sums of the gains: a
 * gain counts below zero if its flow takes from the stock of its row. With
 * the trace T and the determinant D of J, the eigenvalues are complex if
 * T^2 < 4 D. The result is the second limit in ticks, or QK_NO_TIME if the
 * loop does not swing.
 *
 * For T < 0 the swing is damped, and an explicit step is stable only below
 * |T| / D. The second limit is half of that step, |T| / (2 D), with no
 * floor (quad-k77). With very little damping that limit is short and a run
 * is slow, but the swing decays as it must. A floor made a damped swing grow
 * whenever its damping ratio |T| / (2 root(D)) was below half of the
 * tolerance.
 *
 * For T >= 0, a swing with no damping or one that grows by its laws, no
 * explicit step is stable (quad-tkx). The second limit is then the floor
 * tolerance / root(D): explicit steps add about step × root(D) / 2 to the
 * size of a swing for each radian, so the swing gains at most half of the
 * tolerance in size for each radian, as the rule of the tolerance gives for
 * a swing of one rate. The tolerance is the smallest tolerance of the flows
 * of the loop (least_tolerance). The root rounds up, so the floor is not
 * longer than its exact value. */
/* The trace of the signed gains of a loop of two stocks in units of 10^-36
 * per tick: the sum of the gains on the diagonal, each rounded toward zero.
 * *sign is the sign of the exact sum: a trace below one unit of 10^-36 per
 * tick is 0 in *out, and its sign still says if the swing is damped. False
 * if a term does not fit the arithmetic: then the caller keeps the trace in
 * the unit of the sums. */
static bool trace_fine(QkInstance *inst, QkCall *call, const Loop *lp, km_i128 *out, int *sign)
{
    const LoopGain *gains = &inst->g->lgains[lp->gain0];
    const Raw *raw = &inst->raw[lp->gain0];
    const int tick = inst->host->tick_scale(call);
    km_i128 sum = 0;
    int low = INT32_MAX;
    for (uint32_t i = 0; i < lp->ngain; i++) {
        if (gains[i].row != gains[i].column || raw[i].lg == LG_NONE || raw[i].mid == 0) continue;
        if (raw[i].scale < low) low = raw[i].scale;
        const int e = raw[i].scale + tick + 36;
        km_i128 v = raw[i].mid;
        if (e >= 0) {
            if (e > 36 || km_abs(v) > KM_I128_MAX / 4 / km_pow10(e)) return false;
            v *= km_pow10(e);
        } else {
            v = -e > 36 ? 0 : v / km_pow10(-e);
        }
        sum += gains[i].minus ? -v : v;
        if (km_abs(sum) > KM_I128_MAX / 4) return false;
    }
    *out = sum;
    *sign = sum < 0 ? -1 : sum > 0;
    if (sum || low == INT32_MAX) return true;
    /* the exact sum at the finest scale of the terms, for its sign */
    km_i128 exact = 0;
    for (uint32_t i = 0; i < lp->ngain; i++) {
        if (gains[i].row != gains[i].column || raw[i].lg == LG_NONE || raw[i].mid == 0) continue;
        const int d = raw[i].scale - low;
        if (d > 18 || km_abs((km_i128) raw[i].mid) > KM_I128_MAX / 4 / km_pow10(d)) return true;   /* the sign stays 0 */
        const km_i128 v = (km_i128) raw[i].mid * km_pow10(d);
        exact += gains[i].minus ? -v : v;
        if (km_abs(exact) > KM_I128_MAX / 4) return true;
    }
    *sign = exact < 0 ? -1 : exact > 0;
    return true;
}

static int64_t swing_step(QkInstance *inst, QkCall *call, const Loop *lp)
{
    const LoopGain *gains = &inst->g->lgains[lp->gain0];
    const km_i128 *mid = &inst->mid[lp->gain0];
    km_i128 j[2][2] = { { 0, 0 }, { 0, 0 } };
    for (uint32_t i = 0; i < lp->ngain; i++) {
        km_i128 *c = &j[gains[i].row][gains[i].column];
        *c += gains[i].minus ? -mid[i] : mid[i];
        if (*c > GAIN_MOST) *c = GAIN_MOST;
        if (*c < -GAIN_MOST) *c = -GAIN_MOST;
    }
    /* |J_ij| <= 2^62: T fits 2^63, each product 2^124, D 2^125, T^2 2^126 and 4 D 2^127 */
    km_i128 t = j[0][0] + j[1][1], d = j[0][0] * j[1][1] - j[0][1] * j[1][0];
    /* The trace comes again from the gains on the diagonal, in units of 10^-36 per tick, each rounded toward
     * zero. The unit of the sums rounds a size below one unit up to one unit: for a trace of a few units that
     * made the limit much too long, or turned its sign (quad-14k). A gain on the diagonal has no exponent of
     * the balance. With the fine trace, T^2 < 4 D is T36^2 / 10^36 < 4 D */
    km_i128 fine;
    int sign = 0;
    const bool have = trace_fine(inst, call, lp, &fine, &sign) && km_abs(fine) < ((km_i128) 1 << 62);
    if (d <= 0) return QK_NO_TIME;
    if (have ? (km_u128) (fine * fine) / ((km_u128) GAIN_ONE * GAIN_ONE) >= 4 * (km_u128) d : (km_u128) (t * t) >= 4 * (km_u128) d)
        return QK_NO_TIME;
    /* A damped swing with a trace below one unit of 10^-36 per tick has the limit 0, so its step is one tick */
    const bool damped = have ? sign < 0 : t < 0;
    /* T < 0: |T| / (2 D) in ticks. The units of T are 10^-18 per tick (10^-36 for the fine trace), and of D
     * 10^-36 per tick^2. T >= 0: tolerance / root(D) in ticks. The tolerance is in units of 10^-9, and root(D)
     * of 10^-18 per tick */
    const km_i128 step = !damped ? (km_i128) least_tolerance(inst, call, lp) * 1000000000 / (km_i128) root_up((km_u128) d)
                         : have  ? (fine < 0 ? -fine / (2 * d) : 0)
                                 : -t * GAIN_ONE / (2 * d);
    return step < 1 ? 1 : step >= QK_NO_TIME ? QK_NO_TIME - 1 : (int64_t) step;
}

/* --- the size rule: a gain that follows the stock (quad-lp5) --- */

/* The kernel reads each gain at the start of a step. A gain can follow a
 * stock, and then it can grow by much inside one step. For a leak that
 * saturates, most × volume / (volume + half), the gain grows by 10^6 from a
 * full tank to an empty one, while the rate stays almost the same. For a
 * leak of volume² / k the gain is zero at an empty tank. The limit from the
 * gains at the start of the step is then far too long. The stock goes past
 * zero, or far past its balance.
 *
 * The compiler finds each stock of a loop that a gain of the loop follows.
 * The laws make a gain from sums, differences, products and quotients. If a
 * product or a quotient of the stock makes the gain large, the gain is large
 * near zero, and a change of the stock by a part of its size changes the
 * gain by a bounded factor. So in one step all flows on the stock move it by
 * at most 1/SIZE_PART of its size.
 *
 * The reason for 2: the gain limit keeps a step at half a time constant,
 * and explicit steps become unstable at two time constants. So a gain can
 * grow by a factor of 4 inside a step. A stock that falls by a half makes a
 * gain of 1 / volume² 4 times larger. A stock that grows by a half makes a
 * gain of volume³ 3.4 times larger.
 *
 * An empty stock has the size of one quantum, so a flow can fill it. The
 * stock then grows by a factor at each step. A stock that crosses zero by
 * design crosses it with steps of one quantum and one tick at least, so it
 * does not stall.
 *
 * The owner of the loop keeps the rule, with the net flow of all kernels on
 * the stock. The world stops each kernel at the earliest horizon, so the
 * rule holds for each kernel on the stock. A flow of another kernel can
 * cancel a flow of the owner, and the net flow sees that. */
#define SIZE_PART 2

/* The longest step by the size rule for one stock, in ticks, or QK_NO_TIME
 * for no limit. */
/* The flows of the kernel on the stock of the size rule sz, added with their
 * signs: x × 10^-low quanta of the stock for each tick, in *x and *low.
 * False if a rate or a ratio has no bound, or if the sum does not fit: the
 * caller then takes the shortest step, one tick. */
static bool mine_flow(QkInstance *inst, QkCall *call, const Size *sz, km_i128 *x, int *low)
{
    const QkHost *h = inst->host;
    const Gen *g = inst->g;
    *x = 0;
    *low = INT32_MAX;
    for (uint32_t i = 0; i < sz->nmine; i++) {
        const uint32_t t = g->mines[sz->mine0 + i].transfer;
        int e = g->slots[g->uses[t].rate].scale + h->tick_scale(call) - g->slots[sz->level].scale;
        if (g->uses[t].ratio != QK_NONE) e += g->slots[g->uses[t].ratio].scale;
        if (e < *low) *low = e;
    }
    for (uint32_t i = 0; i < sz->nmine; i++) {
        const Mine *m = &g->mines[sz->mine0 + i];
        const uint32_t t = m->transfer;
        QInterval rv = h->read(call, g->uses[t].rate);
        if (rv.lo == Q_NINF || rv.hi == Q_INF) return false;
        km_i128 f = km_mid(rv);
        int e = g->slots[g->uses[t].rate].scale + h->tick_scale(call) - g->slots[sz->level].scale;
        if (g->uses[t].ratio != QK_NONE) {
            QInterval q = h->read(call, g->uses[t].ratio);
            if (q.lo == Q_NINF || q.hi == Q_INF) return false;
            f *= km_mid(q);                                          /* two int64 values: it fits */
            e += g->slots[g->uses[t].ratio].scale;
        }
        const int d = e - *low;
        if (!f) continue;
        if (d > 36 || km_abs(f) > KM_I128_MAX / 8 / km_pow10(d)) return false;
        *x += (m->minus ? -f : f) * km_pow10(d);
        if (km_abs(*x) > KM_I128_MAX / 8) return false;
    }
    return true;
}

static int64_t size_step(QkInstance *inst, QkCall *call, const Size *sz)
{
    const int8_t was = inst->net[sz - inst->g->sizes];
    const QkHost *h = inst->host;
    const Gen *g = inst->g;
    QInterval v = h->read(call, sz->level), nv = h->read(call, sz->net);
    if (v.lo == Q_NINF || v.hi == Q_INF) return QK_NO_TIME;
    /* the amount that the flows can move in one step: in quanta of the stock, one at least */
    km_i128 part = km_abs((km_i128) km_mid(v)) / SIZE_PART, x;
    if (part < 1) part = 1;
    int e;
    if (nv.lo == Q_NINF || nv.hi == Q_INF) {
        /* A net flow with no bound, as a sum that does not fit its cell, still gives a rule: the flows of
         * this kernel on the stock. That guards the stock against the flows of the owner. A flow of another
         * kernel is not in it (quad-4tl) */
        int low;
        if (!mine_flow(inst, call, sz, &x, &low)) return 1;
        x = km_abs(x);
        e = low;
    } else {
        /* The net flow is x × 10^e quanta of the stock for each tick: the middle of its range, because each
         * kernel moves the middle of the range of each rate, and the rule limits what a step moves. A tap that
         * is a range with the middle 0 adds nothing then, and the rule holds for the other flows (quad-xn6).
         * The larger end would count a move that no kernel makes: hunt6/mmtaprange.quad took 194337 steps
         * with it, and 1191 with the middle */
        x = km_abs((km_i128) km_mid(nv));
        e = g->slots[sz->net].scale + h->tick_scale(call) - g->slots[sz->level].scale;
        /* In the state of the stall (see stall_state) the rule gives no limit: it would make each step one
         * tick with no end, and the stock is in the rounding of its rates. The gains still limit the step.
         * The stall needs the turn of the middle (see turned) against its sign at the start of the step
         * before also: a real net range with zero at one end keeps its sign, and the rule holds for it
         * (quad-eso) */
        if (stall_state(nv.lo, nv.hi, e) && turned(km_mid(nv), was)) return QK_NO_TIME;
    }
    if (x == 0) return QK_NO_TIME;
    /* the step is part / (x × 10^e) */
    int64_t step = km_scaled_floor(part, -e, x);
    return step < 1 ? 1 : step >= QK_NO_TIME ? QK_NO_TIME - 1 : step;
}

/* The longest step that the loops of the kernel allow, in ticks, or
 * QK_NO_TIME.
 *
 * A loop of stocks and the flows that follow them answer at a rate: the
 * largest size of an eigenvalue of the matrix of the gains, in 1/s, and 1 /
 * rate is the time constant of the loop. A step of more than two time
 * constants makes the stocks swing with a growing size, so the step is at
 * most half of the shortest time constant of the loops that the kernel
 * owns. The world stops each kernel at the earliest horizon, so that limit
 * holds for each kernel on the loop. The size rule of a stock of the loop
 * (see size_step) limits the step also.
 *
 * A loop limits the step only while one of its rates is not zero, or has no
 * bound: a loop at rest moves nothing, so a long step is exact. A gain with
 * no bound does not count in the limit of its loop, and the other gains of
 * the loop still limit the step (quad-b26). The kernel of the flow of that
 * gain watches the flow (see watched), so the flow has a guard also. */
static int64_t loops_step(QkInstance *inst, QkCall *call)
{
    const Gen *g = inst->g;
    int64_t limit = QK_NO_TIME;
    for (uint32_t l = 0; l < g->nloops; l++) {
        const Loop *lp = &g->loops[l];
        bool moving = false;
        for (uint32_t r = 0; r < lp->nrate && !moving; r++) {
            QInterval v = inst->host->read(call, g->lrates[lp->rate0 + r]);
            moving = v.lo == Q_NINF || v.hi == Q_INF || km_mid(v) != 0;
        }
        if (!moving) continue;
        /* the size rule: before the gains, so that it holds also while a gain has no bound */
        for (uint32_t i = 0; i < lp->nsize; i++) {
            int64_t step = size_step(inst, call, &g->sizes[lp->size0 + i]);
            if (step < limit) limit = step;
        }
        /* a gain with no bound counts as zero: the kernel of its flow watches that flow */
        for (uint32_t i = 0; i < lp->ngain; i++) gain_read(inst, call, g->lgains[lp->gain0 + i].slot, &inst->raw[lp->gain0 + i]);
        balance(inst, lp);
        /* the unit of the sums. A gain that is above it after the balance gives the loop a step of one tick */
        const int tick = inst->host->tick_scale(call);
        bool over = false;
        for (uint32_t i = 0; i < lp->ngain; i++) {
            const LoopGain *lg = &g->lgains[lp->gain0 + i];
            const Raw *r = &inst->raw[lp->gain0 + i];
            const int e = r->scale + inst->p[lg->column] - inst->p[lg->row] + tick + 18;
            km_i128 mid;
            over |= gain_units(r->size, e, &inst->size[lp->gain0 + i]);
            gain_units(r->mid < 0 ? 0 - (uint64_t) r->mid : (uint64_t) r->mid, e, &mid);
            inst->mid[lp->gain0 + i] = r->mid < 0 ? -mid : mid;
        }
        if (over) {
            limit = 1;
            continue;
        }
        int64_t step = gain_step(loop_bound(inst, lp));
        if (lp->n == 2) {
            int64_t swing = swing_step(inst, call, lp);
            if (swing < step) step = swing;
        }
        if (step < limit) limit = step;
    }
    return limit;
}

/* True if the kernel watches the rate of the transfer t for turns (ADR 0020
 * section 5). A flow has one guard at least: the gains, or the watch. So the
 * kernel watches a flow that is not guarded, and a flow while one of its own
 * gains has no bound. */
static bool watched(QkInstance *inst, QkCall *call, uint32_t t)
{
    const Gen *g = inst->g;
    if (!g->guarded || !g->guarded[t]) return true;
    for (uint32_t i = g->own0[t]; i < g->own0[t + 1]; i++) {
        QInterval v = inst->host->read(call, g->own[i]);
        if (v.lo == Q_NINF || v.hi == Q_INF) return true;
    }
    return false;
}

/* The step keeps the change of each rate at about `tolerance` of the rate.
 * The kernel knows how much the rate changed in the time since its last
 * change, and assumes the same slope. With no change in that time, the step
 * is as long as that time. A step is at most two times that time, because
 * the kernel does not repeat a step.
 *
 * That rule alone fails near a balance of two flows: each rate changes
 * little, the steps become longer than the time constant, and the stock goes
 * above and below the balance in turn. The gains of the loops limit the step
 * of a guarded flow (see loops_step). For a watched flow, a rate that goes up
 * and down in turn shows the swing. The step then does not grow, and after
 * two turns one after the other the kernel sets a cap of half the last step.
 * The cap grows slowly while the rate goes in one direction. A change that
 * is noise (see moves_stock) is not a turn. */
static QkResult predict(QkInstance *inst, QkCall *call, QkPrediction *out)
{
    const QkHost *h = inst->host;
    const Gen *g = inst->g;
    int64_t now = h->now(call);
    out->horizon = out->event_lo = out->event_hi = QK_NO_TIME;
    /* A change of a rate ends the prediction, and the limit holds for the step after it */
    int64_t limit = loops_step(inst, call);
    for (uint32_t t = 0; t < g->k.ntransfers; t++) {
        const Flow *f = &inst->flow[t];
        int64_t r, ratio, step = 1;
        int shift;
        /* the flow: the rate, or for a flow of a reaction the rate times the ratio (quad-hqx) */
        if (!flow_now(inst, call, t, f, &r, &shift, &ratio)) return QK_ERROR;
        int64_t tol = h->read(call, g->uses[t].tolerance).lo;
        if (f->have) {
            const int64_t old = flow_kept(f, shift);
            int64_t span = now > f->since ? now - f->since : 1;
            int64_t twice = span > INT64_MAX / 2 ? INT64_MAX : 2 * span;
            if (r == old || rounding(inst, call, t, r, old, shift)) {
                step = span;
            } else {
                /* span × tol × max(|r|, |old|) / |r − old|, with tol in units of 10^-9 */
                km_i128 big = abs64(r) > abs64(old) ? abs64(r) : abs64(old);
                km_i128 change = km_abs((km_i128) r - old);
                km_i128 part = (km_i128) tol * big / change;                   /* the allowed part of the span, × 10^9 */
                step = part >= (km_i128) 2000000000 ? twice : (int64_t) ((km_i128) span * part / 1000000000);
            }
            if (step > twice) step = twice;
            if (watched(inst, call, t)) {
                km_i128 diff = (km_i128) r - old;
                bool turn = f->sign && flow_moves(inst, call, t, diff, shift, ratio, span) && (diff > 0 ? 1 : -1) != f->sign;
                if ((turn || f->turns) && step > span) step = span;
                if (f->cap && step > f->cap) step = f->cap;
            }
        }
        /* half of the time constant at most, for each step, also the first one and the one after a jump of a rate */
        if (limit != QK_NO_TIME && step > limit) step = limit;
        int64_t until = km_horizon(now, step);
        if (until < out->horizon) out->horizon = until;
    }
    return QK_OK;
}

static QkResult advance(QkInstance *inst, QkCall *call, int64_t to)
{
    const QkHost *h = inst->host;
    const Gen *g = inst->g;
    int64_t now = h->now(call), dt = to - now;
    for (uint32_t t = 0; t < g->k.ntransfers; t++) {
        Flow *f = &inst->flow[t];
        int64_t r, v, ratio;
        int shift;
        if (!rate_now(inst, call, t, &r) || !flow_now(inst, call, t, f, &v, &shift, &ratio)) return QK_ERROR;
        if (f->have && shift > f->shift) {
            /* the product does not fit with the old shift: the kept flow takes the new one */
            f->rate = flow_kept(f, shift);
            f->shift = (uint8_t) shift;
        }
        if (!f->have) {
            f->have = true;
            f->rate = v;
            f->shift = (uint8_t) shift;
            f->since = now;
        } else if (v != f->rate && !rounding(inst, call, t, v, f->rate, shift)) {
            km_i128 diff = (km_i128) v - f->rate;
            const bool watch = watched(inst, call, t);
            if (watch && flow_moves(inst, call, t, diff, shift, ratio, now - f->since)) {
                int8_t sign = diff > 0 ? 1 : -1;
                f->turns = f->sign && sign != f->sign ? (uint8_t) (f->turns + 1) : 0;
                f->sign = sign;
                if (f->turns >= 2) {
                    f->cap = now - f->since > 1 ? (now - f->since) / 2 : 1;
                    f->turns = 0;
                } else if (f->cap && !f->turns && f->cap < INT64_MAX / 2) {
                    f->cap += f->cap / 16 + 1;
                }
            } else {
                /* Noise: the rate does not swing now, so the turns before it
                 * do not count. Without this, one turn stays in the count
                 * while each later change is noise, and the step cannot grow. */
                f->turns = 0;
                if (!watch) {                                      /* the gains guard the flow again */
                    f->sign = 0;
                    f->cap = 0;
                }
            }
            f->rate = v;
            f->since = now;
        }
        /* amount in quanta of the stock = rate × dt × 10^e, and the rest stays for the next step */
        const QkTransfer *tr = &g->transfers[t];
        int stock = g->slots[tr->from != QK_NONE ? tr->from : tr->to].scale;
        int e = g->slots[g->uses[t].rate].scale + h->tick_scale(call) - stock;
        km_i128 n = (km_i128) r * dt, q;
        if (g->uses[t].ratio != QK_NONE) {
            /* a flow of a reaction: the amount of the reaction, r × dt, times the ratio of the flow */
            int64_t ratio;
            if (!slot_now(inst, call, t, g->uses[t].ratio, "ratio", &ratio)) return QK_ERROR;
            if (!km_mul3(r, ratio, dt, &n)) return too_large(inst, call, t);
            e += g->slots[g->uses[t].ratio].scale;
        }
        if (e >= 0) {
            if (e > 38 || (n != 0 && km_abs(n) > KM_I128_MAX / km_pow10(e))) return too_large(inst, call, t);
            q = n * km_pow10(e);
        } else {
            if (-e > 36) return too_large(inst, call, t);
            km_i128 d = km_pow10(-e), total = n + carry_get(f);
            q = total / d;
            carry_set(f, total - q * d);
        }
        if (q > Q_FMAX || q < Q_FMIN) return too_large(inst, call, t);
        if (q && h->transfer(call, t, (int64_t) q) != QK_HOST_OK) return QK_ERROR;
    }
    /* the sign of the middle of each net flow at the start of this step, for the size rule (see size_step) */
    for (uint32_t i = 0; i < g->nsizes; i++) {
        const QInterval nv = h->read(call, g->sizes[i].net);
        inst->net[i] = (int8_t) (nv.lo == Q_NINF || nv.hi == Q_INF ? 0 : sign_of(km_mid(nv)));
    }
    return QK_OK;
}

/* The saved state: the flows, then the sign of each net flow (see QkInstance) */
static size_t save(QkInstance *inst, void *buf, size_t len)
{
    const size_t flows = inst->g->k.ntransfers * sizeof(Flow), need = flows + inst->g->nsizes;
    if (buf && len >= need) {
        memcpy(buf, inst->flow, flows);
        memcpy((char *) buf + flows, inst->net, inst->g->nsizes);
    }
    return need;
}

static QkResult restore(QkInstance *inst, const void *buf, size_t len)
{
    const size_t flows = inst->g->k.ntransfers * sizeof(Flow), need = flows + inst->g->nsizes;
    if (len != need) return QK_ERROR;
    const int8_t *net = (const int8_t *) ((const char *) buf + flows);
    for (uint32_t i = 0; i < inst->g->nsizes; i++)
        if (net[i] < -1 || net[i] > 1) return QK_ERROR;
    memcpy(inst->flow, buf, flows);
    memcpy(inst->net, net, inst->g->nsizes);
    return QK_OK;
}

void qk_rate_free(QkKernel *k)
{
    if (!k) return;
    Gen *g = (Gen *) k;
    free(g->slots);
    free(g->transfers);
    free(g->uses);
    free(g->loops);
    free(g->lgains);
    free(g->lrates);
    free(g->sizes);
    free(g->mines);
    free(g->ltols);
    free(g->at0);
    free(g->at);
    free(g->own0);
    free(g->own);
    free(g->guarded);
    free(g->names);
    free(g);
}

QkKernel *qk_rate_new(const QkSlot *slots, uint32_t nslots, const QkRateTransfer *transfers, uint32_t ntransfers)
{
    return qk_rate_new_gains(slots, nslots, transfers, ntransfers, NULL, 0, NULL);
}

/* The order of the entries: by kind, then by loop, row, column, slot and transfer. */
static int cmp_gain(const void *x, const void *y)
{
    const QkRateGain *a = x, *b = y;
    const uint32_t ka[] = { a->kind, a->loop, a->row, a->column, a->transfer, a->slot, a->minus };
    const uint32_t kb[] = { b->kind, b->loop, b->row, b->column, b->transfer, b->slot, b->minus };
    for (size_t i = 0; i < sizeof ka / sizeof *ka; i++)
        if (ka[i] != kb[i]) return ka[i] < kb[i] ? -1 : 1;
    return 0;
}

/* A loop has at most this many gains: then M x fits the arithmetic (see loop_bound). */
#define LOOP_GAINS_MOST ((uint32_t) 1 << 20)

/* True if the entry has a meaning (see quad/kernels.h). */
static bool entry_ok(const QkRateGain *a, const QkSlot *slots, uint32_t nslots, uint32_t ntransfers)
{
    const bool slot = a->slot != QK_NONE && a->slot < nslots;
    const bool in = slot && slots[a->slot].role == QK_IN;
    const bool gain = in && !strcmp(slots[a->slot].dimension, "s^-1");
    switch (a->kind) {
    case QK_GAIN_LOOP:
        return gain && a->loop != QK_NONE && a->row != QK_NONE && a->column != QK_NONE && a->transfer == QK_NONE;
    case QK_GAIN_RATE:
        return slot && (in || slots[a->slot].role == QK_STOCK) && a->loop != QK_NONE && a->row == QK_NONE &&
               a->column == QK_NONE && a->transfer == QK_NONE && !a->minus;
    case QK_GAIN_TOL:
        return in && a->loop != QK_NONE && a->row == QK_NONE && a->column == QK_NONE && a->transfer == QK_NONE && !a->minus;
    case QK_GAIN_FLOW:
        return (a->slot == QK_NONE || gain) && a->transfer < ntransfers && a->loop == QK_NONE && a->row == QK_NONE &&
               a->column == QK_NONE && !a->minus;
    case QK_GAIN_LEVEL:
    case QK_GAIN_NET:
        return slot && (in || slots[a->slot].role == QK_STOCK) && a->loop != QK_NONE && a->row != QK_NONE &&
               a->column == QK_NONE && a->transfer == QK_NONE && !a->minus;
    case QK_GAIN_OWN:
        return a->slot == QK_NONE && a->loop != QK_NONE && a->row != QK_NONE && a->column == QK_NONE && a->transfer < ntransfers;
    default:
        return false;
    }
}

/* The loops, their gains and rates, and the gains of each flow, from the
 * entries in the order of cmp_gain. False for entries with no meaning
 * together: gaps in the numbers, a loop with no gain or with too many, a loop
 * with no rate, and a transfer with an entry with no slot and one with a
 * slot. */
static bool build_gains(Gen *g, const QkRateGain *e, uint32_t n, uint32_t ntransfers)
{
    uint32_t nloops = 0, nl = 0, nr = 0, nt = 0, no = 0, nlevel = 0, nnet = 0, nmine = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (i && !cmp_gain(&e[i - 1], &e[i])) return false;      /* two equal entries */
        if (e[i].kind == QK_GAIN_OWN) {
            nmine++;
            continue;
        }
        if (e[i].kind == QK_GAIN_LEVEL || e[i].kind == QK_GAIN_NET) {
            /* one value and one net flow for a stock of a loop with gains */
            if (e[i].loop >= nloops || (i && e[i - 1].kind == e[i].kind && e[i - 1].loop == e[i].loop && e[i - 1].row == e[i].row))
                return false;
            if (e[i].kind == QK_GAIN_LEVEL) nlevel++;
            else nnet++;
            continue;
        }
        if (e[i].kind == QK_GAIN_LOOP) {
            if (e[i].loop > nloops) return false;                  /* a loop number with a gap */
            if (e[i].loop == nloops) nloops++;
            nl++;
        } else if (e[i].kind == QK_GAIN_RATE) {
            if (e[i].loop >= nloops) return false;                 /* a rate of a loop with no gain */
            nr++;
        } else if (e[i].kind == QK_GAIN_TOL) {
            if (e[i].loop >= nloops) return false;                 /* a tolerance of a loop with no gain */
            nt++;
        } else if (e[i].slot != QK_NONE) {
            no++;
        }
    }
    g->loops = calloc(nloops ? nloops : 1, sizeof *g->loops);
    g->lgains = calloc(nl ? nl : 1, sizeof *g->lgains);
    g->lrates = calloc(nr ? nr : 1, sizeof *g->lrates);
    g->sizes = calloc(nlevel ? nlevel : 1, sizeof *g->sizes);
    g->ltols = calloc(nt ? nt : 1, sizeof *g->ltols);
    g->mines = calloc(nmine ? nmine : 1, sizeof *g->mines);
    if (nlevel != nnet) return false;
    g->own0 = calloc(ntransfers + 1, sizeof *g->own0);
    g->own = calloc(no ? no : 1, sizeof *g->own);
    uint8_t *seen = calloc(2 * (size_t) (nl ? nl : 1), 1), *empty = calloc(ntransfers, 1);
    bool ok = g->loops && g->lgains && g->lrates && g->sizes && g->ltols && g->mines && g->own0 && g->own && seen && empty;
    g->nloops = nloops;
    g->nlgains = nl;
    g->nsizes = nlevel;
    nl = nr = nt = 0;
    for (uint32_t i = 0; ok && i < n; i++) {
        if (e[i].kind == QK_GAIN_LOOP) {
            Loop *lp = &g->loops[e[i].loop];
            if (!lp->ngain) lp->gain0 = nl;
            lp->ngain++;
            g->lgains[nl++] = (LoopGain) { e[i].slot, e[i].row, e[i].column, e[i].minus };
        } else if (e[i].kind == QK_GAIN_RATE) {
            Loop *lp = &g->loops[e[i].loop];
            if (!lp->nrate) lp->rate0 = nr;
            lp->nrate++;
            g->lrates[nr++] = e[i].slot;
        } else if (e[i].kind == QK_GAIN_LEVEL || e[i].kind == QK_GAIN_NET || e[i].kind == QK_GAIN_OWN) {
            continue;
        } else if (e[i].kind == QK_GAIN_TOL) {
            Loop *lp = &g->loops[e[i].loop];
            if (!lp->ntol) lp->tol0 = nt;
            lp->ntol++;
            g->ltols[nt++] = e[i].slot;
        } else if (e[i].slot == QK_NONE) {
            empty[e[i].transfer] = 1;
        } else {
            g->own0[e[i].transfer + 1]++;
        }
    }
    /* The stocks of a loop are 0 .. n-1, and each one is a row or a column of a gain */
    for (uint32_t l = 0; ok && l < nloops; l++) {
        Loop *lp = &g->loops[l];
        const LoopGain *lg = &g->lgains[lp->gain0];
        ok = lp->ngain <= LOOP_GAINS_MOST && lp->nrate > 0;       /* a loop with no rate never moves, so it never limits */
        for (uint32_t i = 0; ok && i < lp->ngain; i++) {
            ok = lg[i].row < 2 * lp->ngain && lg[i].column < 2 * lp->ngain;
            if (ok && lg[i].row >= lp->n) lp->n = lg[i].row + 1;
            if (ok && lg[i].column >= lp->n) lp->n = lg[i].column + 1;
        }
        memset(seen, 0, 2 * (size_t) g->nlgains);
        for (uint32_t i = 0; ok && i < lp->ngain; i++) seen[lg[i].row] = seen[lg[i].column] = 1;
        for (uint32_t s = 0; ok && s < lp->n; s++) ok = seen[s];
        if (lp->n > g->most) g->most = lp->n;
    }
    /* The size rules: the entries of each kind are in the order of their loops and stocks, so the value and the
     * net flow of one stock have the same place in the two kinds. The stock is a stock of the loop */
    const QkRateGain *level = e, *net = e;
    while (level < e + n && level->kind != QK_GAIN_LEVEL) level++;
    while (net < e + n && net->kind != QK_GAIN_NET) net++;
    for (uint32_t i = 0; ok && i < nlevel; i++) {
        Loop *lp = &g->loops[level[i].loop];
        ok = net[i].loop == level[i].loop && net[i].row == level[i].row && level[i].row < lp->n;
        if (!lp->nsize) lp->size0 = i;
        lp->nsize++;
        g->sizes[i] = (Size) { level[i].row, level[i].slot, net[i].slot, 0, 0 };
    }
    /* The transfers of the kernel on a stock of a size rule: also in the order of the loops and the stocks */
    const QkRateGain *mine = e;
    while (mine < e + n && mine->kind != QK_GAIN_OWN) mine++;
    for (uint32_t i = 0, at = 0; ok && i < nmine; i++) {
        while (at < nlevel && (level[at].loop < mine[i].loop || (level[at].loop == mine[i].loop && level[at].row < mine[i].row))) at++;
        ok = at < nlevel && level[at].loop == mine[i].loop && level[at].row == mine[i].row;   /* a transfer on a stock with a rule */
        if (!ok) break;
        if (!g->sizes[at].nmine) g->sizes[at].mine0 = i;
        g->sizes[at].nmine++;
        g->mines[i] = (Mine) { mine[i].transfer, mine[i].minus };
    }
    for (uint32_t t = 0; ok && t < ntransfers; t++) {
        ok = !(empty[t] && g->own0[t + 1]);
        g->own0[t + 1] += g->own0[t];
    }
    for (uint32_t i = 0, at = 0; ok && i < n; i++)
        if (e[i].kind == QK_GAIN_FLOW && e[i].slot != QK_NONE) g->own[at++] = e[i].slot;   /* by transfer, from the order */
    /* A flow has one guard at least: a guarded transfer has an entry of its own */
    for (uint32_t t = 0; ok && g->guarded && t < ntransfers; t++) ok = !g->guarded[t] || empty[t] || g->own0[t + 1] > g->own0[t];
    free(seen);
    free(empty);
    return ok;
}

/* The gains of each stock of each loop, as lists for the balance. A gain on
 * a stock for itself is in the list of that stock once. False if there is
 * no memory. */
static bool loop_lists(Gen *g)
{
    size_t nat0 = 1;
    for (uint32_t l = 0; l < g->nloops; l++) nat0 += g->loops[l].n + 1;
    g->at0 = calloc(nat0, sizeof *g->at0);
    g->at = calloc(2 * (size_t) (g->nlgains ? g->nlgains : 1), sizeof *g->at);
    uint32_t *fill = calloc(g->most ? g->most : 1, sizeof *fill);
    bool ok = g->at0 && g->at && fill;
    uint32_t s0 = 0, base = 0;
    for (uint32_t l = 0; ok && l < g->nloops; l++) {
        Loop *lp = &g->loops[l];
        const LoopGain *lg = &g->lgains[lp->gain0];
        uint32_t *at0 = &g->at0[s0];
        lp->s0 = s0;
        for (uint32_t s = 0; s <= lp->n; s++) at0[s] = 0;
        for (uint32_t i = 0; i < lp->ngain; i++) {
            at0[lg[i].row + 1]++;
            if (lg[i].column != lg[i].row) at0[lg[i].column + 1]++;
        }
        at0[0] = base;
        for (uint32_t s = 0; s < lp->n; s++) at0[s + 1] += at0[s];
        memset(fill, 0, lp->n * sizeof *fill);
        for (uint32_t i = 0; i < lp->ngain; i++) {
            g->at[at0[lg[i].row] + fill[lg[i].row]++] = i;
            if (lg[i].column != lg[i].row) g->at[at0[lg[i].column] + fill[lg[i].column]++] = i;
        }
        base = at0[lp->n];
        s0 += lp->n + 1;
    }
    free(fill);
    return ok;
}

/* True if the slots of each size rule have a meaning together (quad-po1).
 * The value and the net flow are two slots. Neither is the tolerance of a
 * transfer. The net flow has the dimension of the value for each second: the
 * kernel reads both texts with the grammar of ADR 0009 section 10. A text
 * with the name of a base dimension of the world does not parse here,
 * because a kernel is made before the world: then the kernel cannot check
 * the dimensions, and it takes them. */
static bool sizes_ok(const Gen *g, const QkSlot *slots, const QkRateTransfer *transfers, uint32_t ntransfers)
{
    uint32_t n = 0;
    for (uint32_t l = 0; l < g->nloops; l++) n += g->loops[l].nsize;
    for (uint32_t i = 0; i < n; i++) {
        const Size *sz = &g->sizes[i];
        if (sz->level == sz->net) return false;
        for (uint32_t t = 0; t < ntransfers; t++)
            if (transfers[t].tolerance == sz->level || transfers[t].tolerance == sz->net) return false;
        const char *a = slots[sz->level].dimension, *b = slots[sz->net].dimension;
        QDim level, net, second = qdim_base(Q_BASE_TIME), per;
        if (q_parse_dim(a, strlen(a), NULL, 0, &level) != Q_OK || q_parse_dim(b, strlen(b), NULL, 0, &net) != Q_OK) continue;
        if (qdim_div(&level, &second, &per) != Q_OK || !qdim_eq(&per, &net)) return false;
    }
    return true;
}

QkKernel *qk_rate_new_gains(const QkSlot *slots, uint32_t nslots, const QkRateTransfer *transfers, uint32_t ntransfers,
                            const QkRateGain *gains, uint32_t ngains, const bool *guarded)
{
    if (!nslots || !ntransfers || (ngains && !gains)) return NULL;
    for (uint32_t i = 0; i < ngains; i++)
        if (!entry_ok(&gains[i], slots, nslots, ntransfers)) return NULL;
    size_t text = 0;
    for (uint32_t i = 0; i < nslots; i++) text += strlen(slots[i].name) + strlen(slots[i].dimension) + 2;
    for (uint32_t i = 0; i < ntransfers; i++) text += strlen(transfers[i].name) + 1;
    Gen *g = calloc(1, sizeof *g);
    if (!g) return NULL;
    g->slots = calloc(nslots, sizeof *g->slots);
    g->transfers = calloc(ntransfers, sizeof *g->transfers);
    g->uses = calloc(ntransfers, sizeof *g->uses);
    g->names = malloc(text);
    QkRateGain *sorted = malloc((ngains ? ngains : 1) * sizeof *sorted);
    if (guarded) g->guarded = malloc(ntransfers * sizeof *g->guarded);
    if (!g->slots || !g->transfers || !g->uses || !g->names || !sorted || (guarded && !g->guarded)) {
        free(sorted);
        qk_rate_free(&g->k);
        return NULL;
    }
    if (guarded) memcpy(g->guarded, guarded, ntransfers * sizeof *g->guarded);
    if (ngains) memcpy(sorted, gains, ngains * sizeof *sorted);
    qsort(sorted, ngains, sizeof *sorted, cmp_gain);
    bool built = build_gains(g, sorted, ngains, ntransfers) && loop_lists(g) && sizes_ok(g, slots, transfers, ntransfers);
    free(sorted);
    if (!built) {
        qk_rate_free(&g->k);
        return NULL;
    }
    char *p = g->names;
    for (uint32_t i = 0; i < nslots; i++) {
        g->slots[i] = slots[i];
        g->slots[i].name = strcpy(p, slots[i].name);
        p += strlen(p) + 1;
        g->slots[i].dimension = strcpy(p, slots[i].dimension);
        p += strlen(p) + 1;
    }
    for (uint32_t i = 0; i < ntransfers; i++) {
        const QkRateTransfer *u = &transfers[i];
        bool from = u->from != QK_NONE, to = u->to != QK_NONE;
        /* a rate and a tolerance that the kernel reads, and one stock at least.
         * The rate can be a stock of the phenomenon: a speed is the rate of a position */
        bool ok = u->rate < nslots && u->tolerance < nslots && (slots[u->rate].role == QK_IN || slots[u->rate].role == QK_STOCK) &&
                  slots[u->tolerance].role == QK_IN && (from || to) && (!from || u->from < nslots) && (!to || u->to < nslots) &&
                  (u->ratio == QK_NONE || (u->ratio < nslots && slots[u->ratio].role == QK_IN));
        if (!ok) {
            qk_rate_free(&g->k);
            return NULL;
        }
        g->uses[i] = *u;
        g->uses[i].name = strcpy(p, u->name);
        p += strlen(p) + 1;
        g->transfers[i] = (QkTransfer) { g->uses[i].name, u->from, u->to, from && to };
    }
    g->k = (QkKernel) {
        .abi_version = QK_ABI_VERSION,
        .size = sizeof(QkKernel),
        .qr_version = QR_VERSION,
        .name = "native.rate",
        .flags = QK_EVOLVE | QK_PORTABLE | QK_ISOLATED,
        .slots = g->slots,
        .nslots = nslots,
        .transfers = g->transfers,
        .ntransfers = ntransfers,
        .create = create,
        .destroy = destroy,
        .predict = predict,
        .advance = advance,
        .save = save,
        .restore = restore,
    };
    return &g->k;
}
