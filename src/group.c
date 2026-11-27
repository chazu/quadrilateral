#include "group.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The step of a group of stocks: a port of proto/implicit/lab.py (see
 * group.h), with the part below one quantum, the probe, the trial with no
 * gains, the limiter, and a check of the laws over the path of each step. */

typedef __int128 i128;

/* A trace for a developer, from the environment. The stepper reads the environment once: a read in each
 * trial costs time. 0 is not read yet, 1 is off, 2 is on. */
static int trace_trial, trace_step;

static bool trace_on(const char *name, int *state)
{
    if (!*state) *state = getenv(name) ? 2 : 1;
    return *state == 2;
}

/* --- the numbers ------------------------------------------------------------------- */

typedef unsigned __int128 u128;

#define E19 ((i128) 10000000000000000000ULL)

/* 10^k for 0 <= k <= 38 */
static const i128 P10[39] = {
    1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000, 1000000000, 10000000000LL, 100000000000LL,
    1000000000000LL, 10000000000000LL, 100000000000000LL, 1000000000000000LL, 10000000000000000LL,
    100000000000000000LL, 1000000000000000000LL, E19, E19 * 10, E19 * 100, E19 * 1000, E19 * 10000, E19 * 100000,
    E19 * 1000000, E19 * 10000000, E19 * 100000000, E19 * 1000000000, E19 * 10000000000LL, E19 * 100000000000LL,
    E19 * 1000000000000LL, E19 * 10000000000000LL, E19 * 100000000000000LL, E19 * 1000000000000000LL,
    E19 * 10000000000000000LL, E19 * 100000000000000000LL, E19 * 1000000000000000000LL, E19 * E19,
};

static i128 p10(int k) { return P10[k]; }

static const i128 LOW = (i128) 100000000000000000LL, HIGH = (i128) 1000000000000000000LL;   /* 10^17, 10^18 */

/* The count d of the digits of a, with 10^(d-1) <= a < 10^d, for a > 0. The count of the bits gives d or
 * d - 1, and one comparison decides. */
static int digits(i128 a)
{
    const u128 u = (u128) a;
    const uint64_t top = (uint64_t) (u >> 64);
    const int bits = top ? 128 - __builtin_clzll(top) : 64 - __builtin_clzll((uint64_t) u);
    const int d = (bits * 1233) >> 12;                   /* bits × log10(2), rounded down */
    return a >= p10(d) ? d + 1 : d;
}

/* a / 10^d toward zero, for a >= 0. A number of 64 bits uses the division of the machine. */
static i128 cut(i128 a, int d)
{
    const u128 u = (u128) a;
    if (!(u >> 64) && d <= 19) return (i128) ((uint64_t) u / (uint64_t) P10[d]);
    return (i128) (u / (u128) P10[d]);
}

/* v × 10^e with 18 digits, toward zero */
static QgNum make(i128 v, int64_t e)
{
    if (v == 0) return (QgNum) { 0, 0 };
    const bool neg = v < 0;
    i128 a = neg ? -v : v;
    if (a >= HIGH) {
        const int d = digits(a) - 18;
        a = cut(a, d);
        e += d;
    } else if (a < LOW) {
        const int d = 18 - digits(a);
        a *= p10(d);
        e -= d;
    }
    if (e > 100000) e = 100000;          /* far outside each value of a world: the arithmetic saturates */
    if (e < -100000) return (QgNum) { 0, 0 };
    return (QgNum) { neg ? -(int64_t) a : (int64_t) a, (int32_t) e };
}

QgNum qg_num(int64_t m, int e) { return make(m, e); }

QgNum qg_add(QgNum a, QgNum b)
{
    if (!a.m) return b;
    if (!b.m) return a;
    if (a.e < b.e) {
        QgNum t = a;
        a = b;
        b = t;
    }
    const int64_t d = (int64_t) a.e - b.e;
    if (d > 36) return a;
    if (d <= 18) return make((i128) a.m * p10((int) d) + b.m, b.e);
    return make((i128) a.m * p10(18) + (i128) b.m / p10((int) d - 18), (int64_t) b.e + d - 18);
}

QgNum qg_sub(QgNum a, QgNum b) { return qg_add(a, (QgNum) { -b.m, b.e }); }
QgNum qg_mul(QgNum a, QgNum b) { return make((i128) a.m * b.m, (int64_t) a.e + b.e); }

QgNum qg_div(QgNum a, QgNum b)
{
    if (!b.m || !a.m) return (QgNum) { 0, 0 };
    return make((i128) a.m * p10(18) / b.m, (int64_t) a.e - b.e - 18);
}

int qg_cmp(QgNum a, QgNum b)
{
    QgNum d = qg_sub(a, b);
    return d.m > 0 ? 1 : d.m < 0 ? -1 : 0;
}

QgNum qg_abs(QgNum a) { return (QgNum) { a.m < 0 ? -a.m : a.m, a.e }; }

int64_t qg_round(QgNum a, bool *ok)
{
    if (!a.m) return 0;
    if (a.e >= 0) {
        const i128 v = a.e > 2 ? (i128) INT64_MAX + 1 : (i128) a.m * p10(a.e);
        if (v > INT64_MAX || v < -INT64_MAX) {
            if (ok) *ok = false;
            return a.m < 0 ? -INT64_MAX : INT64_MAX;
        }
        return (int64_t) v;
    }
    const int k = -a.e;
    if (k > 19) return 0;
    const i128 u = p10(k), q = a.m / u, r = a.m - q * u, half = u / 2;
    const i128 ar = r < 0 ? -r : r;
    i128 out = q;
    if (ar > half || (ar == half && (q % 2) != 0)) out += a.m < 0 ? -1 : 1;
    return (int64_t) out;
}

/* the whole part of a value that is not negative, at most 10^18 */
static int64_t whole(QgNum a)
{
    if (a.m <= 0) return 0;
    if (a.e >= 1) return 1000000000000000000LL;
    return a.e == 0 ? a.m : -a.e > 18 ? 0 : (int64_t) (a.m / p10(-a.e));
}

static int64_t isqrt64(int64_t v)
{
    if (v <= 0) return 0;
    int64_t r = 1;
    while ((i128) (r + 1) * (r + 1) <= v) {
        int64_t step = 1;
        while ((i128) (r + 2 * step) * (r + 2 * step) <= v) step *= 2;
        r += step;
    }
    return r;
}

static QgNum num_one(void) { return make(1, 0); }
/* --- the stepper --------------------------------------------------------------------- */

enum { ROUNDS = 4, SLACK = 1 };

struct QgStepper {
    uint32_t n, k;
    int32_t *src, *dst;
    int      tick;
    int64_t *floor;              /* for each stock: its floor in quanta, if `has` */
    uint8_t *has;
    QgNum   *carry;              /* for each flow: the part of a quantum that it did not move */
    QgNum   *was;                /* for each stock: its net flow in the step before, in quanta for each second */
    QgNum    hb;                 /* the length of the step before, in seconds */
    bool     before;
    int64_t  h;                  /* the length of the next trial, in ticks */
    QgStats  st;
    /* scratch */
    QgLaws   cache, cur, nxt, probe;
    QgNum   *a, *jm, *res, *rhs, *d, *x, *e, *en, *f, *fp, *allow, *m, *rates, *wd, *move, *tmp;
    int64_t *q, *qn, *qp, *lo, *hi, *xq;   /* the trial state is xq + x: a whole part, and x with |x| <= 1/2 */
    uint32_t *live;
    uint8_t *sure, *lim;
};

static bool laws_new(QgLaws *l, uint32_t n, uint32_t k)
{
    l->rate = calloc(k ? k : 1, sizeof *l->rate);
    l->gain = calloc((size_t) (k ? k : 1) * (n ? n : 1), sizeof *l->gain);
    l->width = calloc(n ? n : 1, sizeof *l->width);
    l->tol = calloc(n ? n : 1, sizeof *l->tol);
    l->on = calloc(n ? n : 1, sizeof *l->on);
    return l->rate && l->gain && l->width && l->tol && l->on;
}

static void laws_free(QgLaws *l)
{
    free(l->rate);
    free(l->gain);
    free(l->width);
    free(l->tol);
    free(l->on);
}

static void laws_copy(QgLaws *to, const QgLaws *from, uint32_t n, uint32_t k)
{
    memcpy(to->rate, from->rate, k * sizeof *to->rate);
    memcpy(to->gain, from->gain, (size_t) k * n * sizeof *to->gain);
    memcpy(to->width, from->width, n * sizeof *to->width);
    memcpy(to->tol, from->tol, n * sizeof *to->tol);
    memcpy(to->on, from->on, n * sizeof *to->on);
}

QgStepper *qg_new(uint32_t n, uint32_t k, const int32_t *src, const int32_t *dst, int tick)
{
    QgStepper *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->n = n;
    s->k = k;
    s->tick = tick;
    s->h = 1;
    const size_t n1 = n ? n : 1, k1 = k ? k : 1, nn = n1 * n1 + n1;
    bool ok = (s->src = calloc(k1, sizeof *s->src)) && (s->dst = calloc(k1, sizeof *s->dst)) &&
              (s->floor = calloc(n1, sizeof *s->floor)) && (s->has = calloc(n1, 1)) && (s->carry = calloc(k1, sizeof *s->carry)) &&
              (s->was = calloc(n1, sizeof *s->was)) && (s->a = calloc(nn, sizeof *s->a)) && (s->jm = calloc(nn, sizeof *s->jm)) &&
              (s->m = calloc(nn, sizeof *s->m)) && (s->res = calloc(n1, sizeof(QgNum))) && (s->rhs = calloc(n1, sizeof(QgNum))) &&
              (s->d = calloc(n1, sizeof(QgNum))) && (s->x = calloc(n1, sizeof(QgNum))) && (s->e = calloc(n1, sizeof(QgNum))) &&
              (s->en = calloc(n1, sizeof(QgNum))) && (s->f = calloc(n1, sizeof(QgNum))) && (s->fp = calloc(n1, sizeof(QgNum))) &&
              (s->allow = calloc(n1, sizeof(QgNum))) && (s->rates = calloc(k1, sizeof(QgNum))) && (s->wd = calloc(n1, sizeof(QgNum))) &&
              (s->move = calloc(n1, sizeof(QgNum))) && (s->tmp = calloc(n1, sizeof(QgNum))) && (s->q = calloc(n1, sizeof(int64_t))) &&
              (s->qn = calloc(n1, sizeof(int64_t))) && (s->qp = calloc(n1, sizeof(int64_t))) && (s->lo = calloc(n1, sizeof(int64_t))) &&
              (s->hi = calloc(n1, sizeof(int64_t))) && (s->xq = calloc(n1, sizeof(int64_t))) && (s->live = calloc(n1, sizeof(uint32_t))) && (s->sure = calloc(n1, 1)) &&
              (s->lim = calloc(k1, 1)) && laws_new(&s->cache, n, k) && laws_new(&s->cur, n, k) && laws_new(&s->nxt, n, k) &&
              laws_new(&s->probe, n, k);
    if (!ok) {
        qg_free(s);
        return NULL;
    }
    if (k) {
        memcpy(s->src, src, k * sizeof *src);
        memcpy(s->dst, dst, k * sizeof *dst);
    }
    return s;
}

void qg_free(QgStepper *s)
{
    if (!s) return;
    void *p[] = { s->src, s->dst, s->floor, s->has, s->carry, s->was, s->a, s->jm, s->m, s->res, s->rhs, s->d, s->x, s->e,
                  s->en, s->f, s->fp, s->allow, s->rates, s->wd, s->move, s->tmp, s->q, s->qn, s->qp, s->lo, s->hi, s->xq, s->live,
                  s->sure, s->lim };
    for (size_t i = 0; i < sizeof p / sizeof *p; i++) free(p[i]);
    laws_free(&s->cache);
    laws_free(&s->cur);
    laws_free(&s->nxt);
    laws_free(&s->probe);
    free(s);
}

void qg_floor(QgStepper *s, uint32_t i, int64_t floor)
{
    if (i >= s->n) return;
    s->has[i] = 1;
    s->floor[i] = floor;
}

void qg_forget(QgStepper *s) { s->before = false; }
void qg_stats(const QgStepper *s, QgStats *out) { *out = s->st; }

static bool laws_read(QgStepper *s, const QgWorld *W, const int64_t *q, QgLaws *out)
{
    memset(out->rate, 0, s->k * sizeof *out->rate);
    memset(out->gain, 0, (size_t) s->k * s->n * sizeof *out->gain);
    memset(out->width, 0, s->n * sizeof *out->width);
    memset(out->tol, 0, s->n * sizeof *out->tol);
    memset(out->on, 0, s->n * sizeof *out->on);
    s->st.reads++;
    return W->read(W->ctx, q, out);
}

/* the net flow of each stock, in quanta for each second */
static void net(const QgStepper *s, const QgNum *rate, QgNum *f)
{
    for (uint32_t i = 0; i < s->n; i++) f[i] = (QgNum) { 0, 0 };
    for (uint32_t k = 0; k < s->k; k++) {
        if (!rate[k].m) continue;
        if (s->src[k] >= 0) f[s->src[k]] = qg_sub(f[s->src[k]], rate[k]);
        if (s->dst[k] >= 0) f[s->dst[k]] = qg_add(f[s->dst[k]], rate[k]);
    }
}

/* the change of the net flow of stock i for one quantum of stock c, at [i × n + c] */
static void jac(const QgStepper *s, const QgNum *gain, QgNum *j)
{
    const uint32_t n = s->n;
    for (size_t i = 0; i < (size_t) n * n; i++) j[i] = (QgNum) { 0, 0 };
    for (uint32_t k = 0; k < s->k; k++)
        for (uint32_t c = 0; c < n; c++) {
            const QgNum g = gain[(size_t) k * n + c];
            if (!g.m) continue;
            if (s->src[k] >= 0) j[(size_t) s->src[k] * n + c] = qg_sub(j[(size_t) s->src[k] * n + c], g);
            if (s->dst[k] >= 0) j[(size_t) s->dst[k] * n + c] = qg_add(j[(size_t) s->dst[k] * n + c], g);
        }
}

/* row i of J times v */
static QgNum row_times(const QgStepper *s, const QgNum *j, uint32_t i, const QgNum *v)
{
    QgNum t = { 0, 0 };
    for (uint32_t c = 0; c < s->n; c++)
        if (v[c].m && j[(size_t) i * s->n + c].m) t = qg_add(t, qg_mul(j[(size_t) i * s->n + c], v[c]));
    return t;
}

/* Gauss elimination with a pivot by size, on the stocks `live` (m of them): A d = rhs. False if A is singular. */
static bool solve(QgStepper *s, const uint32_t *live, uint32_t m, const QgNum *rhs, QgNum *d)
{
    const uint32_t n = s->n, w = m + 1;
    QgNum *a = s->m;
    for (uint32_t r = 0; r < m; r++) {
        for (uint32_t c = 0; c < m; c++) a[(size_t) r * w + c] = s->a[(size_t) live[r] * n + live[c]];
        a[(size_t) r * w + m] = rhs[live[r]];
    }
    for (uint32_t c = 0; c < m; c++) {
        uint32_t p = c;
        for (uint32_t r = c + 1; r < m; r++)
            if (qg_cmp(qg_abs(a[(size_t) r * w + c]), qg_abs(a[(size_t) p * w + c])) > 0) p = r;
        if (!a[(size_t) p * w + c].m) return false;
        if (p != c)
            for (uint32_t k = 0; k <= m; k++) {
                QgNum t = a[(size_t) c * w + k];
                a[(size_t) c * w + k] = a[(size_t) p * w + k];
                a[(size_t) p * w + k] = t;
            }
        for (uint32_t r = c + 1; r < m; r++) {
            if (!a[(size_t) r * w + c].m) continue;
            const QgNum f = qg_div(a[(size_t) r * w + c], a[(size_t) c * w + c]);
            for (uint32_t k = c; k <= m; k++)
                if (a[(size_t) c * w + k].m) a[(size_t) r * w + k] = qg_sub(a[(size_t) r * w + k], qg_mul(f, a[(size_t) c * w + k]));
        }
    }
    for (uint32_t r = m; r-- > 0;) {
        QgNum t = a[(size_t) r * w + m];
        for (uint32_t k = r + 1; k < m; k++)
            if (a[(size_t) r * w + k].m) t = qg_sub(t, qg_mul(a[(size_t) r * w + k], d[live[k]]));
        d[live[r]] = qg_div(t, a[(size_t) r * w + r]);
    }
    return true;
}

/* What a test allows for each stock, in quanta: a part of the move, some quanta, and what its rate cells cannot
 * say (ADR 0027 section 5). With tol / 2 the accuracy rule reads: the net flow of a stock changes by at most the
 * tolerance from one step to the next. Each flow moves whole quanta and keeps a carry of up to half a quantum. */
static void allowance(const QgStepper *s, QgNum h, const QgNum *move, const QgLaws *l, const QgNum *width, QgNum *out)
{
    const QgNum half = make(5, -1);
    for (uint32_t i = 0; i < s->n; i++)
        out[i] = qg_add(qg_add(qg_mul(qg_mul(l->tol[i], half), qg_abs(move[i])), make(SLACK + (int64_t) l->on[i], 0)),
                        qg_mul(h, width[i]));
}

/* The trial state of stock i is base + t: its whole part in xq, and the rest in x. A stock can have 10^18 quanta,
 * and a QgNum has 18 digits, so the part below one quantum is kept apart from the whole part */
static bool set_x(QgStepper *s, uint32_t i, int64_t base, QgNum t)
{
    bool ok = true;
    const int64_t r = qg_round(t, &ok);
    if (!ok || (r > 0 && base > INT64_MAX - r) || (r < 0 && base < INT64_MIN - r)) return false;
    s->xq[i] = base + r;
    s->x[i] = qg_sub(t, make(r, 0));
    return true;
}

/* the trial state of stock i minus `from` quanta */
static QgNum x_minus(const QgStepper *s, uint32_t i, int64_t from) { return qg_add(make(s->xq[i] - from, 0), s->x[i]); }

/* The whole quanta of a trial state: to the nearest, and never below a floor */
static void quanta(const QgStepper *s, int64_t *out)
{
    for (uint32_t i = 0; i < s->n; i++) {
        out[i] = s->xq[i];
        if (s->has[i] && out[i] < s->floor[i]) out[i] = s->floor[i];
    }
}

/* the flow k takes from the stock i in this direction */
static bool takes(const QgStepper *s, uint32_t k, uint32_t i, QgNum r)
{
    return ((int32_t) i == s->src[k] && r.m > 0) || ((int32_t) i == s->dst[k] && r.m < 0);
}

/* The limiter on rates (ADR 0027 section 6): a stock with a floor gives at most what it has above the floor and
 * what the step brings in. Each outflow of such a stock gets smaller by the same part. True if a rate changed. */
static bool shrink(QgStepper *s, QgNum h, const int64_t *q0, QgNum *rates)
{
    bool changed = false;
    for (uint32_t round = 0; round <= s->n; round++) {
        bool again = false;
        for (uint32_t i = 0; i < s->n; i++) {
            if (!s->has[i]) continue;
            QgNum in = { 0, 0 }, out = { 0, 0 };
            for (uint32_t k = 0; k < s->k; k++) {
                if (!rates[k].m || ((int32_t) i != s->src[k] && (int32_t) i != s->dst[k])) continue;
                if (takes(s, k, i, rates[k])) out = qg_add(out, qg_abs(rates[k]));
                else in = qg_add(in, qg_abs(rates[k]));
            }
            if (!out.m) continue;
            const QgNum have = qg_add(make(q0[i] - s->floor[i], 0), qg_mul(h, in)), want = qg_mul(h, out);
            if (qg_cmp(want, have) <= 0) continue;
            again = changed = true;
            const QgNum part = have.m > 0 ? qg_div(have, want) : (QgNum) { 0, 0 };
            for (uint32_t k = 0; k < s->k; k++)
                if (rates[k].m && takes(s, k, i, rates[k])) {
                    rates[k] = qg_mul(rates[k], part);
                    s->lim[k] = 1;
                }
        }
        if (!again) break;
    }
    return changed;
}

/* The limiter on the amounts of a step: a stock with a floor gives at most what it has. Each outflow gets smaller
 * by the same part, and it loses its carry. */
static void limit(QgStepper *s, const int64_t *q0, int64_t *amounts)
{
    for (uint32_t round = 0; round <= s->n; round++) {
        bool again = false;
        for (uint32_t i = 0; i < s->n; i++) {
            if (!s->has[i]) continue;
            __int128 in = 0, out = 0;
            for (uint32_t k = 0; k < s->k; k++) {
                const int64_t a = amounts[k];
                if (!a || ((int32_t) i != s->src[k] && (int32_t) i != s->dst[k])) continue;
                const bool take = ((int32_t) i == s->src[k] && a > 0) || ((int32_t) i == s->dst[k] && a < 0);
                if (take) out += a < 0 ? -(__int128) a : a;
                else in += a < 0 ? -(__int128) a : a;
            }
            const __int128 have = (__int128) q0[i] - s->floor[i] + in;
            if (!out || out <= have) continue;
            again = true;
            for (uint32_t k = 0; k < s->k; k++) {
                const int64_t a = amounts[k];
                const bool take = a && (((int32_t) i == s->src[k] && a > 0) || ((int32_t) i == s->dst[k] && a < 0));
                if (!take) continue;
                const __int128 part = have <= 0 ? 0 : (a < 0 ? -(__int128) a : a) * have / out;
                amounts[k] = (int64_t) (a > 0 ? part : -part);
                s->carry[k] = (QgNum) { 0, 0 };
                s->lim[k] = 1;
            }
        }
        if (!again) return;
    }
}

/* A trial of a step of `ticks` from q0 (lab.py, trial). True if a state holds: then s->rates has the rates to
 * move, s->x the state at the end, and s->wd the half widths.
 *
 * The laws can be read only at whole quanta. The state at the end is a point q of whole quanta and, for some
 * stocks, a part e below one quantum. The rates at q + e are the rates at q and the gains times e. The gains of a
 * stock are used in that way only if the laws confirmed them in this trial: the stock moved by whole quanta and
 * the gains predicted what the laws said, or a probe read the laws one quantum next to q. A stock with gains that
 * are not confirmed has no part e: the laws at q must agree with the state within the allowance. So a wrong gain
 * makes a trial fail, and the step shorter. It does not make a flow that the laws do not show.
 *
 * plain: a trial with no gains at all, after a trial with the gains failed. So wrong gains cost at most what no
 * gains cost. */
static bool trial(QgStepper *s, const QgWorld *W, const int64_t *q0, int64_t ticks, bool plain)
{
    s->st.trials++;
    if (plain) s->st.plain++;
    const uint32_t n = s->n, K = s->k;
    const QgNum h = make(ticks, s->tick), one = num_one(), four = make(4, 0);
    laws_copy(&s->cur, &s->cache, n, K);
    if (plain) memset(s->cur.gain, 0, (size_t) K * n * sizeof *s->cur.gain);
    memcpy(s->q, q0, n * sizeof *q0);
    memset(s->lim, 0, K);
    for (uint32_t i = 0; i < n; i++) {
        s->wd[i] = s->cache.width[i];
        s->e[i] = (QgNum) { 0, 0 };
        s->sure[i] = 0;
    }
    /* ROUNDS + n rounds, and more while each round at least halves the change of the state before it: the laws of a
     * world are rounded, so a trial converges at a rate and not in one round. A trial that does not converge so
     * stops at ROUNDS + n rounds */
    const uint32_t base = ROUNDS + n;
    QgNum prev = { 0, 0 };
    for (uint32_t round = 0; round < 4 * base; round++) {
        net(s, s->cur.rate, s->f);
        jac(s, s->cur.gain, s->jm);
        for (uint32_t i = 0; i < n; i++) {
            for (uint32_t c = 0; c < n; c++) {
                const QgNum v = qg_mul(h, s->jm[(size_t) i * n + c]);
                s->a[(size_t) i * n + c] = i == c ? qg_sub(one, v) : (QgNum) { -v.m, v.e };
            }
            const QgNum flow = qg_add(s->f[i], row_times(s, s->jm, i, s->e));
            s->res[i] = qg_sub(qg_add(make(s->q[i] - q0[i], 0), s->e[i]), qg_mul(h, flow));
            s->rhs[i] = (QgNum) { -s->res[i].m, s->res[i].e };
        }
        uint32_t m = 0;
        for (uint32_t i = 0; i < n; i++) s->live[m++] = i;
        for (;;) {
            for (uint32_t i = 0; i < n; i++) s->d[i] = (QgNum) { 0, 0 };
            if (m && !solve(s, s->live, m, s->rhs, s->d)) {
                s->st.fail_solve++;
                return false;
            }
            bool fits = true;
            for (uint32_t i = 0; i < n && fits; i++) fits = set_x(s, i, s->q[i], qg_add(s->e[i], s->d[i]));
            if (!fits) {
                s->st.fail_solve++;
                return false;
            }
            quanta(s, s->qn);
            /* a stock that stays at its quantum, with gains that are not confirmed, has no part e */
            uint32_t keep = 0;
            for (uint32_t r = 0; r < m; r++)
                if (s->qn[s->live[r]] != s->q[s->live[r]] || s->sure[s->live[r]]) s->live[keep++] = s->live[r];
            if (keep == m) break;
            m = keep;
        }
        for (uint32_t i = 0; i < n; i++) s->move[i] = x_minus(s, i, q0[i]);
        allowance(s, h, s->move, &s->cache, s->wd, s->allow);
        bool same = true;
        for (uint32_t i = 0; i < n && same; i++) same = s->qn[i] == s->q[i];
        if (trace_on("QG_TRACE", &trace_trial)) {
            fprintf(stderr, "  trial %lld plain %d round %u: q %lld e %lldE%d x %lldE%d qn %lld sure %d same %d res %lldE%d\n", (long long) ticks, plain, round,
                    (long long) s->q[0], (long long) s->e[0].m, s->e[0].e, (long long) s->xq[0], s->x[0].e, (long long) s->qn[0], s->sure[0], same,
                    (long long) s->res[0].m, s->res[0].e);
        }
        if (same) {
            for (uint32_t i = 0; i < n; i++) s->en[i] = x_minus(s, i, s->q[i]);
            uint8_t *in_live = (uint8_t *) s->tmp;          /* n bytes of scratch */
            memset(in_live, 0, n);
            for (uint32_t r = 0; r < m; r++) in_live[s->live[r]] = 1;
            int bad = -1;
            for (uint32_t i = 0; i < n && bad < 0; i++) {
                if (in_live[i]) continue;
                const QgNum flow = qg_add(s->f[i], row_times(s, s->jm, i, s->en));
                const QgNum r = qg_sub(make(s->q[i] - q0[i], 0), qg_mul(h, flow));
                if (qg_cmp(qg_mul(qg_abs(r), four), s->allow[i]) > 0) bad = (int) i;
            }
            if (bad < 0) {
                for (uint32_t k = 0; k < K; k++) {
                    QgNum r = s->cur.rate[k];
                    for (uint32_t c = 0; c < n; c++)
                        if (s->en[c].m && s->cur.gain[(size_t) k * n + c].m) r = qg_add(r, qg_mul(s->cur.gain[(size_t) k * n + c], s->en[c]));
                    s->rates[k] = r;
                }
                /* the limiter belongs to the trial: what a stock at its floor cannot give does not move, and the
                 * state at the end is the state after the limiter */
                if (shrink(s, h, q0, s->rates)) {
                    net(s, s->rates, s->f);
                    for (uint32_t i = 0; i < n; i++)
                        if (!set_x(s, i, q0[i], qg_mul(h, s->f[i]))) return false;
                }
                return true;
            }
            /* a probe: the laws one quantum next to q, in the direction that the stock wants to go */
            const uint32_t i = (uint32_t) bad;
            int64_t way = s->res[i].m > 0 ? -1 : 1;
            if (s->has[i] && s->q[i] + way < s->floor[i]) way = 1;
            memcpy(s->qp, s->q, n * sizeof *s->qp);
            s->qp[i] += way;
            s->st.probes++;
            if (!laws_read(s, W, s->qp, &s->probe)) {
                s->st.fail_read++;
                return false;
            }
            net(s, s->probe.rate, s->fp);
            for (uint32_t k = 0; k < n; k++) {
                const QgNum want = qg_mul(s->jm[(size_t) k * n + i], make(way, 0));
                const QgNum miss = qg_mul(h, qg_sub(qg_sub(s->fp[k], s->f[k]), want));
                if (qg_cmp(qg_abs(miss), s->allow[k]) > 0) {
                    s->st.fail_agree++;
                    return false;
                }
            }
            s->sure[i] = 1;
            continue;
        }
        QgNum step = { 0, 0 };
        for (uint32_t i = 0; i < n; i++) {
            const QgNum c = qg_abs(make(s->qn[i] - s->q[i], 0));
            if (qg_cmp(c, step) > 0) step = c;
        }
        if (round + 1 >= base && (round == 0 || qg_cmp(qg_add(step, step), prev) > 0)) break;
        prev = step;
        if (!laws_read(s, W, s->qn, &s->nxt)) {
            s->st.fail_read++;
            return false;
        }
        if (plain) memset(s->nxt.gain, 0, (size_t) K * n * sizeof *s->nxt.gain);
        net(s, s->nxt.rate, s->fp);
        QgNum *act = s->en;
        for (uint32_t i = 0; i < n; i++) {
            act[i] = make(s->qn[i] - s->q[i], 0);
            if (qg_cmp(s->nxt.width[i], s->wd[i]) > 0) s->wd[i] = s->nxt.width[i];
            s->move[i] = make(s->qn[i] - q0[i], 0);
        }
        allowance(s, h, s->move, &s->cache, s->wd, s->allow);
        bool agree = true;
        for (uint32_t i = 0; i < n && agree; i++) {
            const QgNum miss = qg_mul(h, qg_sub(qg_sub(s->fp[i], s->f[i]), row_times(s, s->jm, i, act)));
            agree = qg_cmp(qg_abs(miss), s->allow[i]) <= 0;
        }
        for (uint32_t i = 0; i < n; i++) {
            if (!agree) s->sure[i] = 0;
            else if (act[i].m) s->sure[i] = 1;
            s->e[i] = s->sure[i] ? x_minus(s, i, s->qn[i]) : (QgNum) { 0, 0 };
        }
        memcpy(s->q, s->qn, n * sizeof *s->q);
        memcpy(s->cur.rate, s->nxt.rate, K * sizeof *s->cur.rate);
        memcpy(s->cur.gain, s->nxt.gain, (size_t) K * n * sizeof *s->cur.gain);
    }
    s->st.fail_rounds++;
    return false;
}

/* The worst ratio of the error of a step to its allowance (lab.py, error). The error is about half of the change
 * of the net flow inside the step, times the step. The net flow of a stock is what the stock moved for each second:
 * in this step, and in the step before. After a change from outside there is no step before, and the laws give the
 * net flow at the start. */
static QgNum error(QgStepper *s, const int64_t *q0, int64_t ticks)
{
    const uint32_t n = s->n;
    const QgNum h = make(ticks, s->tick);
    QgNum *was = s->fp, hb = h;
    for (uint32_t i = 0; i < n; i++) s->move[i] = x_minus(s, i, q0[i]);
    if (!s->before) net(s, s->cache.rate, was);
    else {
        memcpy(was, s->was, n * sizeof *was);
        hb = s->hb;
    }
    allowance(s, h, s->move, &s->cache, s->wd, s->allow);
    QgNum worst = { 0, 0 };
    const QgNum hh = qg_div(qg_mul(h, h), qg_add(h, hb));
    for (uint32_t i = 0; i < n; i++) {
        const QgNum e = qg_div(qg_mul(hh, qg_abs(qg_sub(qg_div(s->move[i], h), was[i]))), s->allow[i]);
        if (qg_cmp(e, worst) > 0) worst = e;
    }
    return worst;
}

/* The path check: the laws over the box from the start to the end of the step. A rate or a ratio with no bound
 * over that box says that the path crosses a place where the laws have no value, as the pole of a law. A step to
 * the other side of it took a second root of V1 = V0 + h f(V1), where the laws agree, and the exact curve never
 * goes there. False if the path fails. No read if no stock moved by a quantum. */
static bool path_ok(QgStepper *s, const QgWorld *W, const int64_t *q0)
{
    bool moved = false, ok = true;
    for (uint32_t i = 0; i < s->n; i++) {
        const int64_t end = s->xq[i];
        s->lo[i] = end < q0[i] ? end : q0[i];
        s->hi[i] = end < q0[i] ? q0[i] : end;
        moved |= s->lo[i] != s->hi[i];
    }
    if (!ok) return false;
    if (!moved || !W->path) return true;
    s->st.paths++;
    return W->path(W->ctx, s->lo, s->hi);
}

int64_t qg_step(QgStepper *s, const QgWorld *W, const int64_t *q0, int64_t limit_ticks, int64_t *amounts, bool *limited)
{
    const uint32_t n = s->n;
    if (!laws_read(s, W, q0, &s->cache)) return 0;
    int64_t ticks = s->h < limit_ticks ? s->h : limit_ticks, first;
    if (ticks < 1) ticks = 1;
    first = ticks;
    bool got;
    QgNum worst = { 0, 0 };
    const QgNum unit = num_one(), tenk = make(10000, 0);
    for (;;) {
        got = trial(s, W, q0, ticks, false);
        if (!got) got = trial(s, W, q0, ticks, true);
        if (got && !path_ok(s, W, q0)) {
            s->st.fail_path++;
            got = false;
        }
        if (got) worst = error(s, q0, ticks);
        if ((got && qg_cmp(worst, unit) <= 0) || ticks == 1) break;
        if (!got) ticks = ticks / 2 > 1 ? ticks / 2 : 1;
        else {
            s->st.fail_accuracy++;
            const int64_t room = isqrt64(whole(qg_div(tenk, worst)));
            __int128 t = (__int128) ticks * 9 * room / 1000;
            if (t > ticks / 2) t = ticks / 2;
            ticks = t > 1 ? (int64_t) t : 1;
        }
    }
    const QgNum h = make(ticks, s->tick);
    if (!got) {
        memcpy(s->rates, s->cache.rate, s->k * sizeof *s->rates);       /* one tick with the rates now: nothing shorter exists */
        memset(s->lim, 0, s->k);
        worst = unit;
        s->st.one_tick++;
    }
    for (uint32_t k = 0; k < s->k; k++) {
        const QgNum x = qg_add(qg_mul(s->rates[k], h), s->carry[k]);
        bool ok = true;
        const int64_t m = qg_round(x, &ok);
        amounts[k] = m;
        s->carry[k] = qg_sub(x, make(m, 0));
    }
    limit(s, q0, amounts);
    bool any = false;
    for (uint32_t k = 0; k < s->k; k++) {
        limited[k] = s->lim[k] != 0;
        any |= limited[k];
    }
    if (any) s->st.limited++;
    for (uint32_t i = 0; i < n; i++) s->was[i] = (QgNum) { 0, 0 };
    for (uint32_t k = 0; k < s->k; k++) {
        if (s->src[k] >= 0) s->was[s->src[k]] = qg_sub(s->was[s->src[k]], make(amounts[k], 0));
        if (s->dst[k] >= 0) s->was[s->dst[k]] = qg_add(s->was[s->dst[k]], make(amounts[k], 0));
    }
    for (uint32_t i = 0; i < n; i++) s->was[i] = qg_div(s->was[i], h);
    s->hb = h;
    s->before = true;
    if (!(ticks == first && first == limit_ticks && limit_ticks < s->h)) {
        /* the next trial: longer by the root of the room that the error left, at most 4 times. A step that only
         * a stop made short does not change it */
        int64_t grow = 4000;
        if (worst.m) {
            const int64_t g = 900 * isqrt64(whole(qg_div(tenk, worst))) / 100;
            if (g < grow) grow = g;
        }
        if (grow < 500) grow = 500;
        __int128 next = (__int128) ticks * grow / 1000;
        s->h = next < 1 ? 1 : next > (__int128) INT64_MAX / 8 ? INT64_MAX / 8 : (int64_t) next;
    }
    s->st.steps++;
    if (ticks == limit_ticks) s->st.at_limit++;
    if (trace_on("QG_DEBUG", &trace_step)) {
        fprintf(stderr, "step %llu: ticks %lld got %d worst %lldE%d q0", (unsigned long long) s->st.steps, (long long) ticks, got,
                (long long) worst.m, worst.e);
        for (uint32_t i = 0; i < n && i < 4; i++) fprintf(stderr, " %lld", (long long) q0[i]);
        fprintf(stderr, " | amounts");
        for (uint32_t k = 0; k < s->k && k < 4; k++) fprintf(stderr, " %lld", (long long) amounts[k]);
        fprintf(stderr, "\n");
    }
    return ticks;
}

/* --- the state -------------------------------------------------------------------------- */

static void put64(unsigned char **p, uint64_t v)
{
    for (int i = 0; i < 8; i++) *(*p)++ = (unsigned char) (v >> (8 * i));
}

static uint64_t get64(const unsigned char **p)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v |= (uint64_t) *(*p)++ << (8 * i);
    return v;
}

static void put_num(unsigned char **p, QgNum x)
{
    put64(p, (uint64_t) x.m);
    put64(p, (uint64_t) (int64_t) x.e);
}

static QgNum get_num(const unsigned char **p)
{
    QgNum x;
    x.m = (int64_t) get64(p);
    x.e = (int32_t) (int64_t) get64(p);
    return x;
}

size_t qg_save(const QgStepper *s, void *buf, size_t len)
{
    const size_t need = 16 * ((size_t) s->k + s->n + 1) + 16;
    if (!buf || len < need) return need;
    unsigned char *p = buf;
    for (uint32_t k = 0; k < s->k; k++) put_num(&p, s->carry[k]);
    for (uint32_t i = 0; i < s->n; i++) put_num(&p, s->was[i]);
    put_num(&p, s->hb);
    put64(&p, s->before);
    put64(&p, (uint64_t) s->h);
    return need;
}

bool qg_restore(QgStepper *s, const void *buf, size_t len)
{
    if (len != qg_save(s, NULL, 0)) return false;
    const unsigned char *p = buf;
    for (uint32_t k = 0; k < s->k; k++) s->carry[k] = get_num(&p);
    for (uint32_t i = 0; i < s->n; i++) s->was[i] = get_num(&p);
    s->hb = get_num(&p);
    s->before = get64(&p) != 0;
    s->h = (int64_t) get64(&p);
    return s->h >= 1;
}

uint64_t qg_hash(const QgStepper *s, uint64_t h)
{
    const size_t need = qg_save(s, NULL, 0);
    unsigned char *buf = malloc(need);
    if (!buf) return h;
    qg_save(s, buf, need);
    for (size_t i = 0; i < need; i++) h = (h ^ buf[i]) * 0x100000001b3ULL;
    free(buf);
    return h;
}
