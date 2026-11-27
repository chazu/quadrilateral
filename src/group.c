#include "group.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The step of a group of stocks: a port of proto/implicit/lab.py (see
 * group.h). This is milestone 1 and 2 of the prototype: a trial holds only
 * at whole quanta, and the laws at that state must agree with it. It has no
 * part below one quantum, no probe, no trial with no gains, and no limiter. */

typedef __int128 i128;

/* --- the numbers ------------------------------------------------------------------- */

static i128 p10(int k)
{
    i128 v = 1;
    while (k-- > 0) v *= 10;
    return v;
}

static const i128 LOW = (i128) 100000000000000000LL, HIGH = (i128) 1000000000000000000LL;   /* 10^17, 10^18 */

static int digits(i128 a)
{
    int d = 1;
    for (i128 t = 10; d < 38 && a >= t; t *= 10) d++;
    return d;
}

/* v × 10^e with 18 digits, toward zero */
static QgNum make(i128 v, int64_t e)
{
    if (v == 0) return (QgNum) { 0, 0 };
    const bool neg = v < 0;
    i128 a = neg ? -v : v;
    if (a >= HIGH) {
        const int d = digits(a) - 18;
        a /= p10(d);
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
    QgNum   *carry;              /* for each flow: the part of a quantum that it did not move */
    QgNum   *was;                /* for each stock: its net flow in the step before, in quanta for each second */
    QgNum    hb;                 /* the length of the step before, in seconds */
    bool     before;
    int64_t  h;                  /* the length of the next trial, in ticks */
    uint64_t trials, reads, steps;
    /* scratch */
    QgLaws   cache, cur, nxt;
    bool     have_cache;
    QgNum   *a, *jm, *res, *d, *x, *f, *allow, *m, *rates, *wd;
    int64_t *q, *qn;
    uint32_t *live;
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
    const size_t nn = (size_t) (n ? n : 1) * (n ? n : 1) + (n ? n : 1);
    s->src = calloc(k ? k : 1, sizeof *s->src);
    s->dst = calloc(k ? k : 1, sizeof *s->dst);
    s->carry = calloc(k ? k : 1, sizeof *s->carry);
    s->was = calloc(n ? n : 1, sizeof *s->was);
    s->a = calloc(nn, sizeof *s->a);
    s->jm = calloc(nn, sizeof *s->jm);
    s->res = calloc(n ? n : 1, sizeof *s->res);
    s->d = calloc(n ? n : 1, sizeof *s->d);
    s->x = calloc(n ? n : 1, sizeof *s->x);
    s->f = calloc(n ? n : 1, sizeof *s->f);
    s->allow = calloc(n ? n : 1, sizeof *s->allow);
    s->m = calloc(nn, sizeof *s->m);
    s->rates = calloc(k ? k : 1, sizeof *s->rates);
    s->wd = calloc(n ? n : 1, sizeof *s->wd);
    s->q = calloc(n ? n : 1, sizeof *s->q);
    s->qn = calloc(n ? n : 1, sizeof *s->qn);
    s->live = calloc(n ? n : 1, sizeof *s->live);
    bool ok = s->src && s->dst && s->carry && s->was && s->a && s->jm && s->res && s->d && s->x && s->f && s->allow &&
              s->m && s->rates && s->wd && s->q && s->qn && s->live && laws_new(&s->cache, n, k) &&
              laws_new(&s->cur, n, k) && laws_new(&s->nxt, n, k);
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
    free(s->src);
    free(s->dst);
    free(s->carry);
    free(s->was);
    free(s->a);
    free(s->jm);
    free(s->res);
    free(s->d);
    free(s->x);
    free(s->f);
    free(s->allow);
    free(s->m);
    free(s->rates);
    free(s->wd);
    free(s->q);
    free(s->qn);
    free(s->live);
    laws_free(&s->cache);
    laws_free(&s->cur);
    laws_free(&s->nxt);
    free(s);
}

void qg_forget(QgStepper *s) { s->before = false; }

void qg_counts(const QgStepper *s, uint64_t *trials, uint64_t *reads, uint64_t *steps)
{
    *trials = s->trials;
    *reads = s->reads;
    *steps = s->steps;
}

static bool laws_read(QgStepper *s, QgRead read, void *ctx, const int64_t *q, QgLaws *out)
{
    memset(out->rate, 0, s->k * sizeof *out->rate);
    memset(out->gain, 0, (size_t) s->k * s->n * sizeof *out->gain);
    memset(out->width, 0, s->n * sizeof *out->width);
    memset(out->tol, 0, s->n * sizeof *out->tol);
    memset(out->on, 0, s->n * sizeof *out->on);
    s->reads++;
    return read(ctx, q, out);
}

/* the net flow of each stock, in quanta for each second */
static void net(const QgStepper *s, const QgNum *rate, QgNum *f)
{
    for (uint32_t i = 0; i < s->n; i++) f[i] = (QgNum) { 0, 0 };
    for (uint32_t k = 0; k < s->k; k++) {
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
            for (uint32_t k = c; k <= m; k++) a[(size_t) r * w + k] = qg_sub(a[(size_t) r * w + k], qg_mul(f, a[(size_t) c * w + k]));
        }
    }
    for (uint32_t r = m; r-- > 0;) {
        QgNum t = a[(size_t) r * w + m];
        for (uint32_t k = r + 1; k < m; k++) t = qg_sub(t, qg_mul(a[(size_t) r * w + k], d[live[k]]));
        d[live[r]] = qg_div(t, a[(size_t) r * w + r]);
    }
    return true;
}

/* What a test allows for each stock, in quanta: a part of the move, some quanta, and what its rate cells cannot
 * say. With tol / 2 the accuracy rule reads: the net flow of a stock changes by at most the tolerance from one
 * step to the next. Each flow moves whole quanta and keeps a carry of up to half a quantum. */
static void allowance(const QgStepper *s, QgNum h, const QgNum *move, const QgLaws *l, const QgNum *width, QgNum *out)
{
    const QgNum half = make(5, -1);
    for (uint32_t i = 0; i < s->n; i++)
        out[i] = qg_add(qg_add(qg_mul(qg_mul(l->tol[i], half), qg_abs(move[i])), make(SLACK + (int64_t) l->on[i], 0)),
                        qg_mul(h, width[i]));
}

/* A trial of a step of `ticks` from q0. True if a state holds: then s->rates has the rates to move, s->x the
 * state at the end, and s->wd the half widths. A trial holds only at whole quanta, where the laws agree with it
 * within the allowance. So a wrong gain makes a trial fail, and the step shorter: it cannot make a flow that the
 * laws do not show. */
static bool trial(QgStepper *s, QgRead read, void *ctx, const int64_t *q0, int64_t ticks)
{
    s->trials++;
    const uint32_t n = s->n;
    const QgNum h = make(ticks, s->tick), one = num_one(), four = make(4, 0);
    laws_copy(&s->cur, &s->cache, n, s->k);
    memcpy(s->q, q0, n * sizeof *q0);
    for (uint32_t i = 0; i < n; i++) s->wd[i] = s->cache.width[i];
    QgNum *move = s->d;            /* reused after the solve */
    for (uint32_t round = 0; round < ROUNDS + n; round++) {
        net(s, s->cur.rate, s->f);
        jac(s, s->cur.gain, s->jm);
        for (uint32_t i = 0; i < n; i++) {
            for (uint32_t c = 0; c < n; c++) {
                QgNum v = qg_mul(h, s->jm[(size_t) i * n + c]);
                s->a[(size_t) i * n + c] = i == c ? qg_sub(one, v) : (QgNum) { -v.m, v.e };
            }
            const QgNum r = qg_sub(make(s->q[i] - q0[i], 0), qg_mul(h, s->f[i]));
            s->res[i] = (QgNum) { -r.m, r.e };        /* the right side: minus the residual */
        }
        uint32_t m = 0;
        for (uint32_t i = 0; i < n; i++) s->live[m++] = i;
        for (;;) {
            for (uint32_t i = 0; i < n; i++) s->d[i] = (QgNum) { 0, 0 };
            if (m && !solve(s, s->live, m, s->res, s->d)) return false;
            bool ok = true;
            for (uint32_t i = 0; i < n; i++) {
                s->x[i] = qg_add(make(s->q[i], 0), s->d[i]);
                s->qn[i] = qg_round(s->x[i], &ok);
            }
            if (!ok) return false;
            /* a stock that stays at its quantum has no part below it: it is pinned, and the others solve again */
            uint32_t keep = 0;
            for (uint32_t r = 0; r < m; r++)
                if (s->qn[s->live[r]] != s->q[s->live[r]]) s->live[keep++] = s->live[r];
            if (keep == m) break;
            m = keep;
        }
        bool same = true;
        for (uint32_t i = 0; i < n && same; i++) same = s->qn[i] == s->q[i];
        if (same) {
            /* the laws at q must agree with the step: |q - q0 - h f(q)| × 4 within the allowance */
            for (uint32_t i = 0; i < n; i++) move[i] = make(s->q[i] - q0[i], 0);
            allowance(s, h, move, &s->cache, s->wd, s->allow);
            for (uint32_t i = 0; i < n; i++) {
                const QgNum r = qg_sub(make(s->q[i] - q0[i], 0), qg_mul(h, s->f[i]));
                if (qg_cmp(qg_mul(qg_abs(r), four), s->allow[i]) > 0) return false;
            }
            memcpy(s->rates, s->cur.rate, s->k * sizeof *s->rates);
            for (uint32_t i = 0; i < n; i++) s->x[i] = make(s->q[i], 0);
            return true;
        }
        if (!laws_read(s, read, ctx, s->qn, &s->nxt)) return false;
        for (uint32_t i = 0; i < n; i++)
            if (qg_cmp(s->nxt.width[i], s->wd[i]) > 0) s->wd[i] = s->nxt.width[i];
        memcpy(s->cur.rate, s->nxt.rate, s->k * sizeof *s->cur.rate);
        memcpy(s->cur.gain, s->nxt.gain, (size_t) s->k * n * sizeof *s->cur.gain);
        memcpy(s->q, s->qn, n * sizeof *s->q);
    }
    return false;
}

/* The worst ratio of the error of a step to its allowance. The error is about half of the change of the net
 * flow inside the step, times the step. The net flow of a stock is what the stock moved for each second: in this
 * step, and in the step before. After a change from outside there is no step before, and the laws give the net
 * flow at the start. */
static QgNum error(QgStepper *s, const int64_t *q0, int64_t ticks)
{
    const uint32_t n = s->n;
    const QgNum h = make(ticks, s->tick);
    QgNum *move = s->res, *was = s->f, hb = h;
    for (uint32_t i = 0; i < n; i++) move[i] = qg_sub(s->x[i], make(q0[i], 0));
    if (!s->before) net(s, s->cache.rate, was);
    else {
        memcpy(was, s->was, n * sizeof *was);
        hb = s->hb;
    }
    allowance(s, h, move, &s->cache, s->wd, s->allow);
    QgNum worst = { 0, 0 };
    const QgNum hh = qg_div(qg_mul(h, h), qg_add(h, hb));
    for (uint32_t i = 0; i < n; i++) {
        const QgNum e = qg_div(qg_mul(hh, qg_abs(qg_sub(qg_div(move[i], h), was[i]))), s->allow[i]);
        if (qg_cmp(e, worst) > 0) worst = e;
    }
    return worst;
}

int64_t qg_step(QgStepper *s, QgRead read, void *ctx, const int64_t *q0, int64_t limit, int64_t *amounts)
{
    const uint32_t n = s->n;
    if (!laws_read(s, read, ctx, q0, &s->cache)) return 0;
    if (limit < 1) limit = 1;
    int64_t ticks = s->h < limit ? s->h : limit, first;
    if (ticks < 1) ticks = 1;
    first = ticks;
    bool got;
    QgNum worst = { 0, 0 };
    const QgNum unit = num_one(), tenk = make(10000, 0);
    for (;;) {
        got = trial(s, read, ctx, q0, ticks);
        if (got) worst = error(s, q0, ticks);
        if ((got && qg_cmp(worst, unit) <= 0) || ticks == 1) break;
        if (!got) ticks = ticks / 2 > 1 ? ticks / 2 : 1;
        else {
            const int64_t room = isqrt64(whole(qg_div(tenk, worst)));
            i128 t = (i128) ticks * 9 * room / 1000;
            if (t > ticks / 2) t = ticks / 2;
            ticks = t > 1 ? (int64_t) t : 1;
        }
    }
    const QgNum h = make(ticks, s->tick);
    if (!got) {
        memcpy(s->rates, s->cache.rate, s->k * sizeof *s->rates);       /* one tick with the rates now: nothing shorter exists */
        worst = unit;
    }
    for (uint32_t i = 0; i < n; i++) s->was[i] = (QgNum) { 0, 0 };
    for (uint32_t k = 0; k < s->k; k++) {
        const QgNum x = qg_add(qg_mul(s->rates[k], h), s->carry[k]);
        bool ok = true;
        const int64_t m = qg_round(x, &ok);
        amounts[k] = m;
        s->carry[k] = qg_sub(x, make(m, 0));
        if (s->src[k] >= 0) s->was[s->src[k]] = qg_sub(s->was[s->src[k]], make(m, 0));
        if (s->dst[k] >= 0) s->was[s->dst[k]] = qg_add(s->was[s->dst[k]], make(m, 0));
    }
    for (uint32_t i = 0; i < n; i++) s->was[i] = qg_div(s->was[i], h);
    s->hb = h;
    s->before = true;
    if (!(ticks == first && first == limit && limit < s->h)) {
        /* the next trial: longer by the root of the room that the error left, at most 4 times. A step that only
         * a stop made short does not change it */
        int64_t grow = 4000;
        if (worst.m) {
            const int64_t g = 900 * isqrt64(whole(qg_div(tenk, worst))) / 100;
            if (g < grow) grow = g;
        }
        if (grow < 500) grow = 500;
        i128 next = (i128) ticks * grow / 1000;
        s->h = next < 1 ? 1 : next > (i128) INT64_MAX / 8 ? INT64_MAX / 8 : (int64_t) next;
    }
    s->steps++;
    if (getenv("QG_DEBUG")) {
        fprintf(stderr, "step %llu: ticks %lld got %d worst %lldE%d q0", (unsigned long long) s->steps, (long long) ticks, got, (long long) worst.m, worst.e);
        for (uint32_t i = 0; i < n && i < 4; i++) fprintf(stderr, " %lld", (long long) q0[i]);
        fprintf(stderr, " | rates");
        for (uint32_t k = 0; k < s->k && k < 4; k++) fprintf(stderr, " %lldE%d", (long long) s->rates[k].m, s->rates[k].e);
        fprintf(stderr, " | amounts");
        for (uint32_t k = 0; k < s->k && k < 4; k++) fprintf(stderr, " %lld", (long long) amounts[k]);
        fprintf(stderr, " | gain00 %lldE%d\n", (long long) s->cache.gain[0].m, s->cache.gain[0].e);
    }
    return ticks;
}
