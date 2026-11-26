#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kmath.h"
#include "quad/kernels.h"

/* native.rate (see quad/kernels.h, docs/adr/0020). Integer arithmetic only. */

/* The gains of one stock: `n` entries of `gains` from `first`. shared: a
 * flow of another kernel moves the stock, or a stock in a loop with it. */
typedef struct { uint32_t stock, first, n; bool shared; } Row;

typedef struct {
    QkKernel        k;          /* first, so that a QkKernel pointer is a Gen pointer */
    QkSlot         *slots;
    QkTransfer     *transfers;
    QkRateTransfer *uses;
    QkRateGain     *gains;      /* the gains of the stocks of the kernel (ADR 0025), in the order of their rows */
    uint32_t        ngains;
    Row            *rows;       /* one row for each stock with gains */
    uint32_t        nrows;
    uint32_t       *trow;       /* for each transfer: the row of its source and the row of its sink, or QK_NONE */
    bool           *guarded;    /* for each transfer: the gains are its guard. NULL: no transfer */
    char           *names;
} Gen;

/* What the kernel keeps for one transfer. rate: the rate at the last time
 * that the kernel saw it change. since: that time. sign: the direction of
 * that change. turns: how many of the last changes turned the direction, one
 * after the other, with no change that is noise between them. cap: the longest step, or 0 for no limit. carry: the part
 * of the amount that is smaller than one quantum of the stock, in units of
 * one quantum of the rate for one tick. */
typedef struct {
    bool    have;
    int8_t  sign;
    uint8_t turns;
    int64_t rate, since, cap;
    int64_t carry_hi;
    uint64_t carry_lo;
} Flow;

struct QkInstance {
    const QkHost *host;
    const Gen    *g;
    uint8_t      *loose;        /* for each row: a gain of it has no bound now. Not state: answer() writes it */
    Flow          flow[];
};

static km_i128 carry_get(const Flow *f) { return (km_i128) (((km_u128) (uint64_t) f->carry_hi << 64) | f->carry_lo); }

static void carry_set(Flow *f, km_i128 v)
{
    f->carry_hi = (int64_t) (v >> 64);
    f->carry_lo = (uint64_t) v;
}

static QkResult create(const QkKernel *self, const QkHost *host, QkCall *call, QkInstance **out)
{
    (void) call;
    const Gen *g = (const Gen *) self;
    QkInstance *inst = calloc(1, sizeof *inst + (g->k.ntransfers ? g->k.ntransfers : 1) * sizeof(Flow));
    if (!inst) return QK_ERROR;
    inst->loose = calloc(g->nrows ? g->nrows : 1, 1);
    if (!inst->loose) {
        free(inst);
        return QK_ERROR;
    }
    inst->host = host;
    inst->g = g;
    *out = inst;
    return QK_OK;
}

static void destroy(QkInstance *inst)
{
    free(inst->loose);
    free(inst);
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

/* --- the gains of a stock (ADR 0024, ADR 0025) --- */

/* One per tick, in the unit of the sums below: 10^-18 per tick. A sum stops
 * at GAIN_MOST. The step is one tick then, and no sum is too large for the
 * arithmetic. */
#define GAIN_ONE  ((km_i128) 1000000000 * 1000000000)
#define GAIN_MOST (4 * GAIN_ONE)

/* The size of the gain in a slot, in units of 10^-18 per tick. False if the
 * gain has no bound. */
static bool gain_size(QkInstance *inst, QkCall *call, uint32_t slot, km_i128 *out)
{
    const QkHost *h = inst->host;
    QInterval v = h->read(call, slot);
    if (v.lo == Q_NINF || v.hi == Q_INF) return false;
    km_i128 size = km_abs((km_i128) v.lo) > km_abs((km_i128) v.hi) ? km_abs((km_i128) v.lo) : km_abs((km_i128) v.hi);
    /* to 1/tick with 18 decimals: the scale of the slot and of the tick */
    int e = inst->g->slots[slot].scale + h->tick_scale(call) + 18;
    if (size == 0) *out = 0;
    else if (e >= 0) *out = e > 20 || size > GAIN_MOST / km_pow10(e) ? GAIN_MOST : size * km_pow10(e);
    else *out = -e > 36 ? 0 : size / km_pow10(-e);
    if (*out > GAIN_MOST) *out = GAIN_MOST;
    return true;
}

/* The smallest r with r × r >= v. */
static km_u128 root_up(km_u128 v)
{
    km_u128 r = 0, rest = v, bit = (km_u128) 1 << 126;
    while (bit > rest) bit >>= 2;
    while (bit) {
        if (rest >= r + bit) {
            rest -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return rest ? r + 1 : r;
}

/* Half of the time constant for an answer rate in units of 10^-18 per tick:
 * a count of ticks, or QK_NO_TIME for the rate zero. */
static int64_t gain_step(km_i128 rate)
{
    if (rate <= 0) return QK_NO_TIME;
    km_i128 limit = GAIN_ONE / (2 * rate);
    return limit < 1 ? 1 : limit >= QK_NO_TIME ? QK_NO_TIME - 1 : (int64_t) limit;
}

/* The longest step that the gains allow, in ticks, or QK_NO_TIME.
 *
 * A stock and the flows that follow it are a loop. The answer rate of the
 * stock says how fast the loop answers, in 1/s, and 1 / rate is its time
 * constant. A step of more than two time constants makes the stock swing
 * with a growing size, so the step is at most half of the shortest time
 * constant of the stocks that the kernel moves.
 *
 * The answer rate of a stock is the sum of three parts. The compiler gives
 * the gains of each part, for the flows of all kernels on the stock:
 *
 * - the sizes of the gains of the flows on the stock for the stock;
 * - for a pair with another stock: the root of (the gains of the flows on
 *   this stock for the other) × (the gains of the flows on the other stock
 *   for this one). The sizes of the two stocks are not in this number;
 * - the sizes of the gains for a stock of a larger loop, which the compiler
 *   gives with the sizes of the stocks at the start.
 *
 * A gain with no bound gives no limit. The row of its stock is loose then,
 * and the kernel watches the flows on that stock (see watched).
 *
 * shared: the same limit for the stocks that the kernel shares with another
 * kernel only. */
static int64_t answer(QkInstance *inst, QkCall *call, int64_t *shared)
{
    const Gen *g = inst->g;
    km_i128 most = 0, most_shared = 0;
    for (uint32_t r = 0; r < g->nrows; r++) {
        const Row *row = &g->rows[r];
        const uint32_t end = row->first + row->n;
        km_i128 sum = 0;
        bool bounded = true;
        for (uint32_t i = row->first; i < end;) {
            const QkRateGain *a = &g->gains[i];
            km_i128 size = 0;
            if (a->pair == QK_NONE) {
                if (a->gain != QK_NONE && !gain_size(inst, call, a->gain, &size)) bounded = false;
                sum += size;
                i++;
                continue;
            }
            km_i128 side[2] = { 0, 0 };
            for (const uint32_t pair = a->pair; i < end && g->gains[i].pair == pair; i++) {
                size = 0;
                if (!gain_size(inst, call, g->gains[i].gain, &size)) bounded = false;
                km_i128 *s = &side[g->gains[i].back ? 1 : 0];
                *s = *s + size > GAIN_MOST ? GAIN_MOST : *s + size;
            }
            sum += (km_i128) root_up((km_u128) side[0] * (km_u128) side[1]);
        }
        inst->loose[r] = !bounded;
        if (sum > most) most = sum;
        if (row->shared && sum > most_shared) most_shared = sum;
    }
    if (shared) *shared = gain_step(most_shared);
    return gain_step(most);
}

/* True if the kernel watches the rate of the transfer t for turns (ADR 0020
 * section 5). A flow has one guard at least: the gains, or the watch. So the
 * kernel watches a flow that is not guarded, and a flow on a stock whose
 * row is loose now. Call answer() first. */
static bool watched(const QkInstance *inst, uint32_t t)
{
    const Gen *g = inst->g;
    if (!g->guarded || !g->guarded[t]) return true;
    for (int end = 0; end < 2; end++)
        if (g->trow[2 * t + end] != QK_NONE && inst->loose[g->trow[2 * t + end]]) return true;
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
 * above and below the balance in turn. A rate that goes up and down in turn
 * shows this. The step then does not grow, and after two turns one after the
 * other the kernel sets a cap of half the last step. The cap grows slowly
 * while the rate goes in one direction. A change that is noise (see
 * moves_stock) is not a turn. */
static QkResult predict(QkInstance *inst, QkCall *call, QkPrediction *out)
{
    const QkHost *h = inst->host;
    const Gen *g = inst->g;
    int64_t now = h->now(call);
    out->horizon = out->event_lo = out->event_hi = QK_NO_TIME;
    /* The time constant limits a step in which the kernel moves something. A
     * kernel whose rates are all zero moves nothing, so a long step is exact:
     * a tank at rest needs no steps. A change of a rate ends the prediction,
     * and the limit holds for the step after it. */
    int64_t shared, limit = answer(inst, call, &shared), grid = QK_NO_TIME;
    bool moving = false;
    for (uint32_t t = 0; t < g->k.ntransfers && !moving; t++) {
        int64_t r;
        if (!rate_now(inst, call, t, &r)) return QK_ERROR;
        moving = r != 0;
    }
    if (!moving) limit = shared = QK_NO_TIME;
    /* Each kernel on a stock has the same limit for that stock, but each
     * predicts at its own times. Steps from those times would lie between
     * each other, and the world would stop at each of them. So the limit of
     * a stock that the kernel shares is a grid of the time: the next
     * multiple of the largest power of two that is not above the limit. Two
     * kernels then stop at the same times, also if their limits are not the
     * same. */
    if (shared != QK_NO_TIME && now >= 0) {
        int64_t width = 1;
        while (width <= shared / 2) width *= 2;
        grid = now - now % width + width;
    }
    for (uint32_t t = 0; t < g->k.ntransfers; t++) {
        const Flow *f = &inst->flow[t];
        int64_t r, step = 1;
        if (!rate_now(inst, call, t, &r)) return QK_ERROR;
        int64_t tol = h->read(call, g->uses[t].tolerance).lo;
        if (f->have) {
            int64_t span = now > f->since ? now - f->since : 1;
            int64_t twice = span > INT64_MAX / 2 ? INT64_MAX : 2 * span;
            if (r == f->rate) {
                step = span;
            } else {
                /* span × tol × max(|r|, |old|) / |r − old|, with tol in units of 10^-9 */
                km_i128 big = abs64(r) > abs64(f->rate) ? abs64(r) : abs64(f->rate);
                km_i128 change = km_abs((km_i128) r - f->rate);
                km_i128 part = (km_i128) tol * big / change;                   /* the allowed part of the span, × 10^9 */
                step = part >= (km_i128) 2000000000 ? twice : (int64_t) ((km_i128) span * part / 1000000000);
            }
            if (step > twice) step = twice;
            if (watched(inst, t)) {
                km_i128 diff = (km_i128) r - f->rate;
                bool turn = f->sign && moves_stock(inst, call, t, diff, span) && (diff > 0 ? 1 : -1) != f->sign;
                if ((turn || f->turns) && step > span) step = span;
                if (f->cap && step > f->cap) step = f->cap;
            }
        }
        /* half of the time constant at most, for each step, also the first one and the one after a jump of a rate */
        if (limit != QK_NO_TIME && step > limit) step = limit;
        int64_t until = km_horizon(now, step);
        if (until > grid) until = grid;
        if (until < out->horizon) out->horizon = until;
    }
    return QK_OK;
}

static QkResult advance(QkInstance *inst, QkCall *call, int64_t to)
{
    const QkHost *h = inst->host;
    const Gen *g = inst->g;
    int64_t now = h->now(call), dt = to - now;
    answer(inst, call, NULL);                              /* the rows that are loose now */
    for (uint32_t t = 0; t < g->k.ntransfers; t++) {
        Flow *f = &inst->flow[t];
        int64_t r;
        if (!rate_now(inst, call, t, &r)) return QK_ERROR;
        if (!f->have) {
            f->have = true;
            f->rate = r;
            f->since = now;
        } else if (r != f->rate) {
            km_i128 diff = (km_i128) r - f->rate;
            if (watched(inst, t) && moves_stock(inst, call, t, diff, now - f->since)) {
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
                if (!watched(inst, t)) {                           /* the gains guard the flow again */
                    f->sign = 0;
                    f->cap = 0;
                }
            }
            f->rate = r;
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
    return QK_OK;
}

static size_t save(QkInstance *inst, void *buf, size_t len)
{
    size_t need = inst->g->k.ntransfers * sizeof(Flow);
    if (buf && len >= need) memcpy(buf, inst->flow, need);
    return need;
}

static QkResult restore(QkInstance *inst, const void *buf, size_t len)
{
    size_t need = inst->g->k.ntransfers * sizeof(Flow);
    if (len != need) return QK_ERROR;
    memcpy(inst->flow, buf, need);
    return QK_OK;
}

void qk_rate_free(QkKernel *k)
{
    if (!k) return;
    Gen *g = (Gen *) k;
    free(g->slots);
    free(g->transfers);
    free(g->uses);
    free(g->gains);
    free(g->rows);
    free(g->trow);
    free(g->guarded);
    free(g->names);
    free(g);
}

QkKernel *qk_rate_new(const QkSlot *slots, uint32_t nslots, const QkRateTransfer *transfers, uint32_t ntransfers)
{
    return qk_rate_new_gains(slots, nslots, transfers, ntransfers, NULL, 0, NULL);
}

/* The order of the gains: by stock, then the gains with no pair, then by pair. */
static int cmp_gain(const void *x, const void *y)
{
    const QkRateGain *a = x, *b = y;
    if (a->stock != b->stock) return a->stock < b->stock ? -1 : 1;
    if ((a->pair == QK_NONE) != (b->pair == QK_NONE)) return a->pair == QK_NONE ? -1 : 1;
    if (a->pair != b->pair) return a->pair < b->pair ? -1 : 1;
    return (int) a->back - (int) b->back;
}

QkKernel *qk_rate_new_gains(const QkSlot *slots, uint32_t nslots, const QkRateTransfer *transfers, uint32_t ntransfers,
                            const QkRateGain *gains, uint32_t ngains, const bool *guarded)
{
    /* A gain is of a stock that a transfer of the kernel moves, and it is a
     * slot that the kernel reads. An entry with no gain says that the stock
     * has none, and it has no pair. */
    for (uint32_t i = 0; i < ngains; i++) {
        if (!gains || gains[i].stock >= nslots) return NULL;
        QkRole role = slots[gains[i].stock].role;
        bool moved = false;
        for (uint32_t t = 0; t < ntransfers; t++) moved |= transfers[t].from == gains[i].stock || transfers[t].to == gains[i].stock;
        if (!moved || (role != QK_STOCK && role != QK_LINK)) return NULL;
        if (gains[i].gain == QK_NONE ? gains[i].pair != QK_NONE : gains[i].gain >= nslots || slots[gains[i].gain].role != QK_IN)
            return NULL;
    }
    /* A flow has one guard at least. A transfer that is guarded names the
     * gains as its guard, so each stock that it moves has a row. */
    for (uint32_t t = 0; t < ntransfers; t++)
        for (int end = 0; end < 2 && guarded && guarded[t]; end++) {
            uint32_t stock = end ? transfers[t].to : transfers[t].from;
            bool row = stock == QK_NONE;
            for (uint32_t i = 0; i < ngains; i++) row |= gains[i].stock == stock;
            if (!row) return NULL;
        }
    if (!nslots || !ntransfers) return NULL;
    size_t text = 0;
    for (uint32_t i = 0; i < nslots; i++) text += strlen(slots[i].name) + strlen(slots[i].dimension) + 2;
    for (uint32_t i = 0; i < ntransfers; i++) text += strlen(transfers[i].name) + 1;
    Gen *g = calloc(1, sizeof *g);
    if (!g) return NULL;
    g->slots = calloc(nslots, sizeof *g->slots);
    g->transfers = calloc(ntransfers, sizeof *g->transfers);
    g->uses = calloc(ntransfers, sizeof *g->uses);
    g->names = malloc(text);
    g->gains = malloc((ngains ? ngains : 1) * sizeof *g->gains);
    g->rows = calloc(ngains ? ngains : 1, sizeof *g->rows);
    g->trow = malloc(2 * (size_t) ntransfers * sizeof *g->trow);
    if (guarded) g->guarded = malloc(ntransfers * sizeof *g->guarded);
    if (!g->slots || !g->transfers || !g->uses || !g->names || !g->gains || !g->rows || !g->trow || (guarded && !g->guarded)) {
        qk_rate_free(&g->k);
        return NULL;
    }
    if (guarded) memcpy(g->guarded, guarded, ntransfers * sizeof *g->guarded);
    if (ngains) memcpy(g->gains, gains, ngains * sizeof *g->gains);
    g->ngains = ngains;
    qsort(g->gains, ngains, sizeof *g->gains, cmp_gain);
    for (uint32_t i = 0; i < ngains; i++) {
        if (!g->nrows || g->rows[g->nrows - 1].stock != g->gains[i].stock) g->rows[g->nrows++] = (Row) { g->gains[i].stock, i, 0, false };
        g->rows[g->nrows - 1].n++;
        g->rows[g->nrows - 1].shared |= g->gains[i].shared;
    }
    for (uint32_t t = 0; t < ntransfers; t++)
        for (int end = 0; end < 2; end++) {
            uint32_t stock = end ? transfers[t].to : transfers[t].from;
            g->trow[2 * t + end] = QK_NONE;
            for (uint32_t r = 0; r < g->nrows; r++)
                if (g->rows[r].stock == stock) g->trow[2 * t + end] = r;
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
        .flags = QK_EVOLVE | QK_PORTABLE,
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
