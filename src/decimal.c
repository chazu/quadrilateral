#include "quad/decimal.h"

#include <stdio.h>
#include <string.h>

/* Numbers of 18 digits and intervals of them (docs/adr/0028). Each
 * operation gives an Exact: the exact result, or the exact result truncated
 * toward zero with a mark that a rest is left. Then round_ex rounds it to 18
 * digits in the direction of the bound.
 *
 * The arithmetic uses 64 bits where it can: a product of two mantissas is
 * two numbers in base 10^18 from parts of 9 digits, and a sum splits the
 * smaller number at the place of the unit. Only a quotient divides 128 bits
 * by 64 bits. A division of 128 bits was most of the time of a run (ADR 0028,
 * "Where the time goes"). */

__extension__ typedef unsigned __int128 u128;

#define LOW  ((uint64_t) 100000000000000000ULL)     /* 10^17: the smallest mantissa */
#define HIGH ((uint64_t) 1000000000000000000ULL)    /* 10^18: one more than the largest mantissa */
#define E9   ((uint64_t) 1000000000ULL)

static const uint64_t P10[20] = {
    1ULL, 10ULL, 100ULL, 1000ULL,
    10000ULL, 100000ULL, 1000000ULL, 10000000ULL,
    100000000ULL, 1000000000ULL, 10000000000ULL, 100000000000ULL,
    1000000000000ULL, 10000000000000ULL, 100000000000000ULL, 1000000000000000ULL,
    10000000000000000ULL, 100000000000000000ULL, 1000000000000000000ULL, 10000000000000000000ULL,
};

/* The count of the digits of u > 0 */
static int digits(uint64_t u)
{
    const int t = ((64 - __builtin_clzll(u)) * 1233) >> 12;    /* about log10 of the highest bit */
    return t - (u < P10[t]) + 1;
}

QDec qd_zero(void) { return (QDec) { 0, 0 }; }
QDec qd_ninf(void) { return (QDec) { Q_NINF, 0 }; }
QDec qd_inf(void) { return (QDec) { Q_INF, 0 }; }
bool qd_is_inf(QDec a) { return a.m == Q_NINF || a.m == Q_INF; }

bool qd_valid(QDec a)
{
    if (qd_is_inf(a) || a.m == 0) return a.e == 0;
    const uint64_t m = a.m < 0 ? (uint64_t) -a.m : (uint64_t) a.m;
    return m >= LOW && m < HIGH && a.e >= QD_EMIN && a.e <= QD_EMAX;
}

int qd_sign(QDec a) { return a.m > 0 ? 1 : a.m < 0 ? -1 : 0; }

static uint64_t mag(int64_t v) { return v < 0 ? (uint64_t) 0 - (uint64_t) v : (uint64_t) v; }

/* The value (neg ? -1 : 1) × u × 10^e. With `rest`, the exact magnitude is
 * strictly between u × 10^e and (u + 1) × 10^e, and u has 18 digits or more,
 * so the truncation is not coarser than the result. */
typedef struct { bool neg, rest; uint64_t u; int64_t e; } Exact;

/* An Exact rounded to 18 digits: down for dir < 0, up for dir > 0, toward
 * zero for dir == 0. */
static QDec round_ex(Exact x, int dir)
{
    uint64_t u = x.u;
    int64_t e = x.e;
    bool rest = x.rest;
    if (!u) return qd_zero();
    if (u >= HIGH) {
        const int d = digits(u) - QD_DIGITS;                    /* 1 or 2: u < 2^64 */
        rest |= u % P10[d] != 0;
        u /= P10[d];
        e += d;
    } else if (u < LOW) {
        const int d = QD_DIGITS - digits(u);                    /* an exact value: more digits are zeros */
        u *= P10[d];
        e -= d;
    }
    const bool outward = (dir < 0 && x.neg) || (dir > 0 && !x.neg);
    if (rest && outward && ++u == HIGH) {
        u = LOW;
        e++;
    }
    if (e > QD_EMAX) {
        /* too large: no bound on the outward side, the largest number on the inward side */
        if (outward) return x.neg ? qd_ninf() : qd_inf();
        return (QDec) { x.neg ? -(int64_t) (HIGH - 1) : (int64_t) (HIGH - 1), QD_EMAX };
    }
    if (e < QD_EMIN) {
        /* too small: the smallest number on the outward side, zero on the inward side */
        if (outward) return (QDec) { x.neg ? -(int64_t) LOW : (int64_t) LOW, QD_EMIN };
        return qd_zero();
    }
    return (QDec) { x.neg ? -(int64_t) u : (int64_t) u, (int32_t) e };
}

static Exact of_int(int64_t v, int64_t e) { return (Exact) { v < 0, false, mag(v), e }; }

QDec qd_make(int64_t v, int e, int dir) { return round_ex(of_int(v, e), dir); }

static int inf_rank(QDec a) { return a.m == Q_NINF ? -1 : a.m == Q_INF ? 1 : 0; }

int qd_cmp(QDec a, QDec b)
{
    const int ia = inf_rank(a), ib = inf_rank(b);
    if (ia || ib) return ia < ib ? -1 : ia > ib ? 1 : 0;
    const int sa = qd_sign(a), sb = qd_sign(b);
    if (sa != sb) return sa < sb ? -1 : 1;
    if (!sa) return 0;
    /* one sign: a larger exponent has a larger magnitude */
    int m;
    if (a.e != b.e) m = a.e < b.e ? -1 : 1;
    else {
        const uint64_t ma = mag(a.m), mb = mag(b.m);
        m = ma < mb ? -1 : ma > mb ? 1 : 0;
    }
    return sa > 0 ? m : -m;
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
    if (!a.m) return (QDec) { -(int64_t) LOW, QD_EMIN };
    /* one unit of the 18th digit below: at the exponent one lower, which is exact for 10^17 × 10^e also */
    const uint64_t u = mag(a.m) * 10;
    return round_ex((Exact) { a.m < 0, false, a.m < 0 ? u + 1 : u - 1, (int64_t) a.e - 1 }, -1);
}

QDec qd_next_up(QDec a) { return neg1(qd_next_down(neg1(a))); }

/* --- the operations of two finite numbers ---------------------------------------------- */

/* a + b, for a and b not zero */
static Exact add_ex(QDec a, QDec b)
{
    if (a.e < b.e) {
        const QDec t = a;
        a = b;
        b = t;
    }
    const int64_t d = (int64_t) a.e - b.e;
    const bool na = a.m < 0, same = (a.m < 0) == (b.m < 0);
    const uint64_t x = mag(a.m), y = mag(b.m);
    if (d > QD_DIGITS) {
        /* b is less than one unit of 10^(a.e - 1): a with a rest, one digit finer */
        return (Exact) { na, true, same ? x * 10 : x * 10 - 1, (int64_t) a.e - 1 };
    }
    if (same) {
        if (d <= 1) return (Exact) { na, false, x * P10[d] + y, b.e };     /* less than 1.1 × 10^19 */
        return (Exact) { na, y % P10[d] != 0, x + y / P10[d], a.e };
    }
    if (!d) return x >= y ? (Exact) { na, false, x - y, a.e } : (Exact) { !na, false, y - x, a.e };
    if (d == 1) return (Exact) { na, false, x * 10 - y, b.e };            /* x × 10 > y */
    /* x × 10^d - y = c × 10^d - t, with c = x - y / 10^d more than 9 × 10^16 */
    const uint64_t c = x - y / P10[d], t = y % P10[d];
    if (!t) return (Exact) { na, false, c, a.e };
    const uint64_t w = P10[d] - t;                                        /* (c - 1) × 10^d + w, one digit finer */
    return (Exact) { na, w % P10[d - 1] != 0, (c - 1) * 10 + w / P10[d - 1], (int64_t) a.e - 1 };
}

/* a × b, for a and b not zero: parts of 9 digits, and the product in base 10^18 */
static Exact mul_ex(QDec a, QDec b)
{
    const uint64_t x = mag(a.m), y = mag(b.m);
    const uint64_t xh = x / E9, xl = x % E9, yh = y / E9, yl = y % E9;
    const uint64_t p0 = xl * yl, p1 = xh * yl + xl * yh, p2 = xh * yh;
    uint64_t lo = (p1 % E9) * E9 + p0;                                    /* less than 2 × 10^18 */
    const uint64_t hi = p2 + p1 / E9 + lo / HIGH;                         /* x × y = hi × 10^18 + lo */
    lo %= HIGH;
    const bool neg = (a.m < 0) != (b.m < 0);
    const int64_t e = (int64_t) a.e + b.e + QD_DIGITS;
    if (hi >= LOW) return (Exact) { neg, lo != 0, hi, e };
    /* x, y >= 10^17, so hi >= 10^16: one digit more from lo */
    return (Exact) { neg, lo % LOW != 0, hi * 10 + lo / LOW, e - 1 };
}

/* a / b, for a and b not zero: x × 10^18 / y has 18 or 19 digits */
static Exact div_ex(QDec a, QDec b)
{
    const uint64_t x = mag(a.m), y = mag(b.m);
    const u128 n = (u128) x * HIGH;
    const uint64_t q = (uint64_t) (n / y), r = (uint64_t) (n - (u128) q * y);
    return (Exact) { (a.m < 0) != (b.m < 0), r != 0, q, (int64_t) a.e - b.e - QD_DIGITS };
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

static bool same(QDec a, QDec b) { return a.m == b.m && a.e == b.e; }

/* A bound of a sum. dir < 0: a lower bound, where -inf wins. */
static QDec add_bound(QDec a, QDec b, int dir)
{
    if (qd_is_inf(a)) return a;
    if (qd_is_inf(b)) return b;
    if (!a.m) return b;
    if (!b.m) return a;
    return round_ex(add_ex(a, b), dir);
}

QDecIv qd_add(QDecIv a, QDecIv b)
{
    if (same(a.lo, a.hi) && same(b.lo, b.hi) && !qd_is_inf(a.lo) && !qd_is_inf(b.lo) && a.lo.m && b.lo.m) {
        const Exact s = add_ex(a.lo, b.lo);                    /* two points: one sum, rounded two ways */
        return (QDecIv) { round_ex(s, -1), round_ex(s, 1) };
    }
    return (QDecIv) { add_bound(a.lo, b.lo, -1), add_bound(a.hi, b.hi, 1) };
}

QDecIv qd_sub(QDecIv a, QDecIv b) { return qd_add(a, qd_neg(b)); }

/* One corner of a product or a quotient: an infinity (inf < 0 or > 0), or a value */
typedef struct { int inf; Exact x; } Corner;

static QDec corner_round(Corner c, int dir) { return c.inf ? (c.inf < 0 ? qd_ninf() : qd_inf()) : round_ex(c.x, dir); }

/* 0 × inf is 0: a zero bound times any value of the other interval is 0. */
static Corner mul_corner(QDec x, QDec y)
{
    if (!x.m || !y.m) return (Corner) { 0, { false, false, 0, 0 } };
    if (qd_is_inf(x) || qd_is_inf(y)) return (Corner) { qd_sign(x) * qd_sign(y), { false, false, 0, 0 } };
    return (Corner) { 0, mul_ex(x, y) };
}

/* A finite x over an infinite y is 0, the limit. An infinite x over an
 * infinite y is 0 also: 0 is in the closure of the quotient set, so the hull
 * stays sound. y is not zero. */
static Corner div_corner(QDec x, QDec y)
{
    if (!x.m || qd_is_inf(y)) return (Corner) { 0, { false, false, 0, 0 } };
    if (qd_is_inf(x)) return (Corner) { qd_sign(x) * qd_sign(y), { false, false, 0, 0 } };
    return (Corner) { 0, div_ex(x, y) };
}

/* The hull of the four corners, each rounded outward */
static QDecIv hull(const Corner c[4])
{
    QDecIv r = { corner_round(c[0], -1), corner_round(c[0], 1) };
    for (int i = 1; i < 4; i++) {
        const QDec lo = corner_round(c[i], -1), hi = corner_round(c[i], 1);
        if (qd_cmp(lo, r.lo) < 0) r.lo = lo;
        if (qd_cmp(hi, r.hi) > 0) r.hi = hi;
    }
    return r;
}

QDecIv qd_mul(QDecIv a, QDecIv b)
{
    if (same(a.lo, a.hi) && same(b.lo, b.hi)) {
        const Corner c = mul_corner(a.lo, b.lo);                 /* two points */
        return (QDecIv) { corner_round(c, -1), corner_round(c, 1) };
    }
    if (a.lo.m >= 0 && b.lo.m >= 0)                              /* two intervals that are not negative */
        return (QDecIv) { corner_round(mul_corner(a.lo, b.lo), -1), corner_round(mul_corner(a.hi, b.hi), 1) };
    const Corner c[4] = { mul_corner(a.lo, b.lo), mul_corner(a.lo, b.hi), mul_corner(a.hi, b.lo), mul_corner(a.hi, b.hi) };
    return hull(c);
}

QDecIv qd_div(QDecIv a, QDecIv b)
{
    if (qd_sign(b.lo) <= 0 && qd_sign(b.hi) >= 0) return qd_top();
    if (same(a.lo, a.hi) && same(b.lo, b.hi)) {
        const Corner c = div_corner(a.lo, b.lo);                 /* two points */
        return (QDecIv) { corner_round(c, -1), corner_round(c, 1) };
    }
    if (a.lo.m >= 0 && b.lo.m > 0)                               /* a not negative over b positive */
        return (QDecIv) { corner_round(div_corner(a.lo, b.hi), -1), corner_round(div_corner(a.hi, b.lo), 1) };
    const Corner c[4] = { div_corner(a.lo, b.lo), div_corner(a.lo, b.hi), div_corner(a.hi, b.lo), div_corner(a.hi, b.hi) };
    return hull(c);
}

/* --- the border with a fixed scale --------------------------------------------------------- */

QDecIv qd_of_fixed(QInterval v, int scale)
{
    if (v.lo == v.hi && v.lo != Q_NINF && v.lo != Q_INF) {
        const Exact x = of_int(v.lo, scale);                    /* a point: one value, rounded two ways */
        return (QDecIv) { round_ex(x, -1), round_ex(x, 1) };
    }
    QDecIv r;
    r.lo = v.lo == Q_NINF ? qd_ninf() : round_ex(of_int(v.lo, scale), -1);
    r.hi = v.hi == Q_INF ? qd_inf() : round_ex(of_int(v.hi, scale), 1);
    return r;
}

/* m × 10^k in whole quanta, rounded down (dir < 0) or up. *ovf is the sign
 * of a result outside the finite range of quanta, else 0. */
static int64_t quanta(QDec a, int64_t k, int dir, int *ovf)
{
    *ovf = 0;
    if (!a.m) return 0;
    const uint64_t u = mag(a.m);
    if (k >= 0) {
        if (k > 18 || (u128) u * P10[k] > (u128) Q_FMAX) {
            *ovf = qd_sign(a);
            return 0;
        }
        const int64_t v = (int64_t) (u * P10[k]);
        return a.m < 0 ? -v : v;
    }
    /* a part of one quantum rounds away from zero on the outward side */
    const uint64_t q = k < -18 ? 0 : u / P10[-k];
    const bool rest = k < -18 || u % P10[-k] != 0;
    const int64_t v = (int64_t) q;
    if (a.m < 0) return rest && dir < 0 ? -v - 1 : -v;
    return rest && dir > 0 ? v + 1 : v;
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
