#include "quad/decimal.h"

#include <stdio.h>
#include <string.h>

/* Numbers of 18 digits and intervals of them (docs/adr/0028). Each
 * operation computes the exact result in __int128, or the exact result
 * truncated toward zero with a mark that it is not exact. Then round_to
 * rounds it to 18 digits in the direction of the bound. */

__extension__ typedef __int128 i128;

#define LOW  ((int64_t) 100000000000000000LL)     /* 10^17: the smallest mantissa */
#define HIGH ((int64_t) 1000000000000000000LL)    /* 10^18: one more than the largest mantissa */

static const uint64_t P10[20] = {
    1ULL, 10ULL, 100ULL, 1000ULL,
    10000ULL, 100000ULL, 1000000ULL, 10000000ULL,
    100000000ULL, 1000000000ULL, 10000000000ULL, 100000000000ULL,
    1000000000000ULL, 10000000000000ULL, 100000000000000ULL, 1000000000000000ULL,
    10000000000000000ULL, 100000000000000000ULL, 1000000000000000000ULL, 10000000000000000000ULL,
};

/* 10^k for 0 <= k <= 38 */
static i128 p10(int k)
{
    if (k < 20) return (i128) P10[k];
    return (i128) P10[19] * (i128) P10[k - 19];
}

/* The count d of the digits of a > 0: 10^(d-1) <= a < 10^d */
static int digits(i128 a)
{
    int d = 1;
    if (a < (i128) HIGH) {
        const int64_t s = (int64_t) a;
        while (d < 18 && s >= (int64_t) P10[d]) d++;
        return d;
    }
    d = 19;
    while (d < 39 && a >= p10(d)) d++;
    return d;
}

QDec qd_zero(void) { return (QDec) { 0, 0 }; }
QDec qd_ninf(void) { return (QDec) { Q_NINF, 0 }; }
QDec qd_inf(void) { return (QDec) { Q_INF, 0 }; }
bool qd_is_inf(QDec a) { return a.m == Q_NINF || a.m == Q_INF; }

bool qd_valid(QDec a)
{
    if (qd_is_inf(a) || a.m == 0) return a.e == 0;
    const int64_t m = a.m < 0 ? -a.m : a.m;
    return m >= LOW && m < HIGH && a.e >= QD_EMIN && a.e <= QD_EMAX;
}

int qd_sign(QDec a) { return a.m > 0 ? 1 : a.m < 0 ? -1 : 0; }

/* The value v × 10^e rounded to 18 digits: down for dir < 0, up for
 * dir > 0, toward zero for dir == 0. If `inexact`, the exact value is not
 * v × 10^e: it is strictly between v × 10^e and (v + sign(v)) × 10^e, so v
 * is the exact value truncated toward zero. A caller gives such a v with 18
 * digits or more, so the truncation is not coarser than the result. */
static QDec round_to(i128 v, int64_t e, bool inexact, int dir)
{
    if (v == 0) return qd_zero();
    const bool neg = v < 0;
    i128 a = neg ? -v : v;
    if (a >= (i128) HIGH) {
        const int d = digits(a) - QD_DIGITS;
        const i128 u = p10(d), r = a % u;
        a /= u;
        e += d;
        inexact |= r != 0;
    } else if (a < (i128) LOW) {
        const int d = QD_DIGITS - digits(a);    /* an exact value: more digits are zeros */
        a *= p10(d);
        e -= d;
    }
    if (inexact && ((dir < 0 && neg) || (dir > 0 && !neg))) {
        a++;
        if (a == (i128) HIGH) {
            a = LOW;
            e++;
        }
    }
    if (e > QD_EMAX) {
        /* too large: no bound on the outward side, the largest number on the inward side */
        if ((dir < 0 && neg) || (dir > 0 && !neg)) return neg ? qd_ninf() : qd_inf();
        return (QDec) { neg ? -(HIGH - 1) : HIGH - 1, QD_EMAX };
    }
    if (e < QD_EMIN) {
        /* too small: the smallest number on the outward side, zero on the inward side */
        if ((dir < 0 && neg) || (dir > 0 && !neg)) return (QDec) { neg ? -LOW : LOW, QD_EMIN };
        return qd_zero();
    }
    return (QDec) { neg ? -(int64_t) a : (int64_t) a, (int32_t) e };
}

QDec qd_make(int64_t v, int e, int dir) { return round_to(v, e, false, dir); }

static int inf_rank(QDec a) { return a.m == Q_NINF ? -1 : a.m == Q_INF ? 1 : 0; }

int qd_cmp(QDec a, QDec b)
{
    const int ia = inf_rank(a), ib = inf_rank(b);
    if (ia || ib) return ia < ib ? -1 : ia > ib ? 1 : 0;
    const int sa = qd_sign(a), sb = qd_sign(b);
    if (sa != sb) return sa < sb ? -1 : 1;
    if (!sa) return 0;
    /* one sign: a larger exponent has a larger magnitude */
    int mag;
    if (a.e != b.e) mag = a.e < b.e ? -1 : 1;
    else {
        const int64_t ma = a.m < 0 ? -a.m : a.m, mb = b.m < 0 ? -b.m : b.m;
        mag = ma < mb ? -1 : ma > mb ? 1 : 0;
    }
    return sa > 0 ? mag : -mag;
}

static QDec neg1(QDec a)
{
    if (a.m == Q_NINF) return qd_inf();
    if (a.m == Q_INF) return qd_ninf();
    return (QDec) { -a.m, a.e };
}

QDec qd_next_down(QDec a)
{
    if (qd_is_inf(a)) return a;
    if (!a.m) return (QDec) { -LOW, QD_EMIN };
    return round_to((i128) a.m * 10 - 1, (int64_t) a.e - 1, false, -1);
}

QDec qd_next_up(QDec a) { return neg1(qd_next_down(neg1(a))); }

/* --- the operations of two finite numbers ---------------------------------------------- */

static QDec add_dir(QDec a, QDec b, int dir)
{
    if (!a.m) return b;
    if (!b.m) return a;
    if (a.e < b.e) {
        const QDec t = a;
        a = b;
        b = t;
    }
    const int64_t d = (int64_t) a.e - b.e;
    if (d <= QD_DIGITS) return round_to((i128) a.m * p10((int) d) + b.m, b.e, false, dir);
    /* b is less than one unit of the exponent w: the result is v × 10^w and a part of one unit */
    int64_t w;
    i128 v;
    if (d <= 37) {
        w = (int64_t) b.e + QD_DIGITS;
        v = (i128) a.m * p10((int) d - QD_DIGITS);
    } else {
        w = (int64_t) a.e - 19;
        v = (i128) a.m * p10(19);
    }
    if ((v < 0) != (b.m < 0)) v += v < 0 ? 1 : -1;    /* truncate toward zero */
    return round_to(v, w, true, dir);
}

static QDec mul_dir(QDec a, QDec b, int dir) { return round_to((i128) a.m * b.m, (int64_t) a.e + b.e, false, dir); }

/* a / b for b not zero */
static QDec div_dir(QDec a, QDec b, int dir)
{
    if (!a.m) return qd_zero();
    const i128 n = (i128) a.m * p10(19), q = n / b.m, r = n % b.m;
    return round_to(q, (int64_t) a.e - b.e - 19, r != 0, dir);
}

/* --- intervals -------------------------------------------------------------------------- */

QDecIv qd_top(void) { return (QDecIv) { qd_ninf(), qd_inf() }; }
QDecIv qd_point(QDec a) { return (QDecIv) { a, a }; }

bool qd_iv_valid(QDecIv a)
{
    return qd_valid(a.lo) && qd_valid(a.hi) && a.lo.m != Q_INF && a.hi.m != Q_NINF && qd_cmp(a.lo, a.hi) <= 0;
}

bool qd_iv_eq(QDecIv a, QDecIv b) { return a.lo.m == b.lo.m && a.lo.e == b.lo.e && a.hi.m == b.hi.m && a.hi.e == b.hi.e; }

bool qd_meet(QDecIv a, QDecIv b, QDecIv *out)
{
    const QDecIv r = { qd_cmp(a.lo, b.lo) >= 0 ? a.lo : b.lo, qd_cmp(a.hi, b.hi) <= 0 ? a.hi : b.hi };
    if (qd_cmp(r.lo, r.hi) > 0) return false;
    *out = r;
    return true;
}

QDecIv qd_neg(QDecIv a) { return (QDecIv) { neg1(a.hi), neg1(a.lo) }; }

QDecIv qd_add(QDecIv a, QDecIv b)
{
    QDecIv r;
    r.lo = a.lo.m == Q_NINF || b.lo.m == Q_NINF ? qd_ninf() : add_dir(a.lo, b.lo, -1);
    r.hi = a.hi.m == Q_INF || b.hi.m == Q_INF ? qd_inf() : add_dir(a.hi, b.hi, 1);
    return r;
}

QDecIv qd_sub(QDecIv a, QDecIv b) { return qd_add(a, qd_neg(b)); }

/* One corner of a product. 0 × inf is 0: a zero bound times any value of
 * the other interval is 0. */
static QDec mul_ext(QDec x, QDec y, int dir)
{
    if (!x.m || !y.m) return qd_zero();
    if (qd_is_inf(x) || qd_is_inf(y)) return qd_sign(x) * qd_sign(y) > 0 ? qd_inf() : qd_ninf();
    return mul_dir(x, y, dir);
}

QDecIv qd_mul(QDecIv a, QDecIv b)
{
    const QDec xs[2] = { a.lo, a.hi }, ys[2] = { b.lo, b.hi };
    QDecIv r = { mul_ext(xs[0], ys[0], -1), mul_ext(xs[0], ys[0], 1) };
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 2; j++) {
            if (!i && !j) continue;
            const QDec lo = mul_ext(xs[i], ys[j], -1), hi = mul_ext(xs[i], ys[j], 1);
            if (qd_cmp(lo, r.lo) < 0) r.lo = lo;
            if (qd_cmp(hi, r.hi) > 0) r.hi = hi;
        }
    return r;
}

/* One corner of a quotient; y does not contain 0. A finite x over an
 * infinite y is 0, the limit. An infinite x over an infinite y is 0 also: 0
 * is in the closure of the quotient set, so the hull stays sound. */
static QDec div_ext(QDec x, QDec y, int dir)
{
    if (!x.m || qd_is_inf(y)) return qd_zero();
    if (qd_is_inf(x)) return qd_sign(x) * qd_sign(y) > 0 ? qd_inf() : qd_ninf();
    return div_dir(x, y, dir);
}

QDecIv qd_div(QDecIv a, QDecIv b)
{
    if (qd_sign(b.lo) <= 0 && qd_sign(b.hi) >= 0) return qd_top();
    const QDec xs[2] = { a.lo, a.hi }, ys[2] = { b.lo, b.hi };
    QDecIv r = { div_ext(xs[0], ys[0], -1), div_ext(xs[0], ys[0], 1) };
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 2; j++) {
            if (!i && !j) continue;
            const QDec lo = div_ext(xs[i], ys[j], -1), hi = div_ext(xs[i], ys[j], 1);
            if (qd_cmp(lo, r.lo) < 0) r.lo = lo;
            if (qd_cmp(hi, r.hi) > 0) r.hi = hi;
        }
    return r;
}

/* --- the border with a fixed scale --------------------------------------------------------- */

QDecIv qd_of_fixed(QInterval v, int scale)
{
    QDecIv r;
    r.lo = v.lo == Q_NINF ? qd_ninf() : round_to(v.lo, scale, false, -1);
    r.hi = v.hi == Q_INF ? qd_inf() : round_to(v.hi, scale, false, 1);
    return r;
}

/* m × 10^k in whole quanta, rounded down (dir < 0) or up. *ovf is the sign
 * of a result outside the finite range of quanta, else 0. */
static int64_t quanta(QDec a, int64_t k, int dir, int *ovf)
{
    *ovf = 0;
    if (!a.m) return 0;
    if (k >= 0) {
        if (k > 18) {
            *ovf = qd_sign(a);
            return 0;
        }
        const i128 v = (i128) a.m * p10((int) k);
        if (v > Q_FMAX || v < Q_FMIN) {
            *ovf = qd_sign(a);
            return 0;
        }
        return (int64_t) v;
    }
    if (k < -38) return dir < 0 ? (a.m < 0 ? -1 : 0) : (a.m > 0 ? 1 : 0);   /* |a| is less than one quantum */
    const i128 u = p10((int) -k);
    i128 q = a.m / u;
    if (a.m % u) q += dir < 0 ? (a.m < 0 ? -1 : 0) : (a.m > 0 ? 1 : 0);
    return (int64_t) q;
}

QInterval qd_to_fixed(QDecIv v, int scale)
{
    QInterval r;
    int ovf;
    if (v.lo.m == Q_NINF) r.lo = Q_NINF;
    else if (v.lo.m == Q_INF) r.lo = Q_FMAX;
    else {
        r.lo = quanta(v.lo, (int64_t) v.lo.e - scale, -1, &ovf);
        if (ovf) r.lo = ovf > 0 ? Q_FMAX : Q_NINF;
    }
    if (v.hi.m == Q_INF) r.hi = Q_INF;
    else if (v.hi.m == Q_NINF) r.hi = Q_FMIN;
    else {
        r.hi = quanta(v.hi, (int64_t) v.hi.e - scale, 1, &ovf);
        if (ovf) r.hi = ovf > 0 ? Q_INF : Q_FMIN;
    }
    return r;
}

/* --- text -------------------------------------------------------------------------------------- */

size_t qd_format(QDec a, char *buf, size_t len)
{
    if (a.m == Q_NINF) return (size_t) snprintf(buf, len, "-inf");
    if (a.m == Q_INF) return (size_t) snprintf(buf, len, "inf");
    if (!a.m) return (size_t) snprintf(buf, len, "0");
    char d[24], out[96];
    int64_t m = a.m < 0 ? -a.m : a.m, e = a.e;
    while (m % 10 == 0) {
        m /= 10;
        e++;
    }
    const int n = snprintf(d, sizeof d, "%lld", (long long) m);
    const int64_t point = n + e;                      /* the digits before the decimal point */
    size_t at = 0;
    if (a.m < 0) out[at++] = '-';
    if (e >= 0 && point <= 21) {
        memcpy(out + at, d, (size_t) n);
        at += (size_t) n;
        for (int64_t i = 0; i < e; i++) out[at++] = '0';
    } else if (e < 0 && point > 0) {
        memcpy(out + at, d, (size_t) point);
        at += (size_t) point;
        out[at++] = '.';
        memcpy(out + at, d + point, (size_t) (n - point));
        at += (size_t) (n - point);
    } else if (point <= 0 && point > -6) {
        out[at++] = '0';
        out[at++] = '.';
        for (int64_t i = 0; i < -point; i++) out[at++] = '0';
        memcpy(out + at, d, (size_t) n);
        at += (size_t) n;
    } else {
        out[at++] = d[0];
        if (n > 1) {
            out[at++] = '.';
            memcpy(out + at, d + 1, (size_t) (n - 1));
            at += (size_t) (n - 1);
        }
        at += (size_t) snprintf(out + at, sizeof out - at, "e%lld", (long long) (point - 1));
    }
    out[at] = 0;
    return (size_t) snprintf(buf, len, "%s", out);
}

void qd_format_interval(QDecIv v, char *buf, size_t len)
{
    char lo[48], hi[48];
    qd_format(v.lo, lo, sizeof lo);
    qd_format(v.hi, hi, sizeof hi);
    if (v.lo.m == Q_NINF && v.hi.m == Q_INF) snprintf(buf, len, "unknown");
    else if (qd_cmp(v.lo, v.hi) == 0) snprintf(buf, len, "%s", lo);
    else if (v.hi.m == Q_INF) snprintf(buf, len, ">= %s", lo);
    else if (v.lo.m == Q_NINF) snprintf(buf, len, "<= %s", hi);
    else snprintf(buf, len, "%s .. %s", lo, hi);
}
