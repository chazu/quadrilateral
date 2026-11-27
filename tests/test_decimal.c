#include <string.h>

#include "quad/decimal.h"
#include "quad/network.h"
#include "test.h"

/* Numbers of 18 digits, and the floating cell of the network (ADR 0028). */

__extension__ typedef __int128 i128;

#define E17 100000000000000000LL      /* 10^17 */
#define E18 1000000000000000000LL     /* 10^18 */

static QDec num(int64_t m, int e) { return qd_make(m, e, 0); }
static QDecIv ivd(QDec lo, QDec hi) { return (QDecIv) { lo, hi }; }
static QDecIv pt(int64_t m, int e) { return qd_point(num(m, e)); }

#define CHECK_DEC(a, m_, e_)          \
    do {                              \
        QDec a__ = (a);               \
        CHECK_I64(a__.m, (m_));       \
        CHECK_I64(a__.e, (e_));       \
    } while (0)

static bool eq(QDec a, QDec b) { return qd_cmp(a, b) == 0; }

void test_dec_form(void)
{
    /* one value has one form: exactly 18 digits */
    CHECK_DEC(num(1, 0), E17, -17);
    CHECK_DEC(num(25, -1), 25 * (E17 / 10), -17);
    CHECK_DEC(num(0, 5), 0, 0);
    CHECK_DEC(num(-7, 3), -7 * E17, -14);
    CHECK(qd_valid(num(123, 0)));
    CHECK(!qd_valid((QDec) { 5, 0 }));
    /* a value of 19 digits rounds by one digit, in the direction asked */
    CHECK_DEC(qd_make(1234567890123456789LL, 0, -1), 123456789012345678LL, 1);
    CHECK_DEC(qd_make(1234567890123456789LL, 0, 1), 123456789012345679LL, 1);
    CHECK_DEC(qd_make(-1234567890123456789LL, 0, -1), -123456789012345679LL, 1);
    CHECK_DEC(qd_make(-1234567890123456789LL, 0, 1), -123456789012345678LL, 1);
    /* the order */
    CHECK(qd_cmp(num(1, -20), num(1, 0)) < 0);
    CHECK(qd_cmp(num(-1, -20), num(-1, 0)) > 0);
    CHECK(qd_cmp(qd_ninf(), num(-1, 300)) < 0);
    CHECK(qd_cmp(qd_inf(), num(1, 300)) > 0);
    CHECK(qd_cmp(num(0, 0), num(-1, -300)) > 0);
    CHECK(qd_cmp(num(3, 0), num(3, 0)) == 0);
}

void test_dec_exact(void)
{
    /* a decimal value is exact: 0.01 × 100 is the point 1 */
    QDecIv hundredth = qd_of_fixed(qi_point(1), -2), hundred = qd_of_fixed(qi_point(100), 0);
    QDecIv one = qd_mul(hundredth, hundred);
    CHECK(eq(one.lo, one.hi));
    CHECK(eq(one.lo, num(1, 0)));
    /* 0.1 + 0.2 is the point 0.3 */
    QDecIv s = qd_add(pt(1, -1), pt(2, -1));
    CHECK(eq(s.lo, s.hi) && eq(s.lo, num(3, -1)));
    /* 10^-18 × 10^-2 is the point 10^-20, where a scale of 12 decimals gives 0 .. 10^-12 */
    QDecIv tiny = qd_mul(qd_of_fixed(qi_point(1), -18), qd_of_fixed(qi_point(1), -2));
    CHECK(eq(tiny.lo, tiny.hi) && eq(tiny.lo, num(1, -20)));
    /* the Planck constant times a frequency: exact with 9 digits and 9 digits */
    QDecIv h = qd_of_fixed(qi_point(662607015), -42), f = qd_of_fixed(qi_point(5), 14);
    QDecIv hf = qd_mul(h, f);
    CHECK(eq(hf.lo, hf.hi) && eq(hf.lo, num(3313035075LL, -28)));
    /* a quotient that is exact */
    QDecIv q = qd_div(pt(1, 0), pt(8, 0));
    CHECK(eq(q.lo, q.hi) && eq(q.lo, num(125, -3)));
}

void test_dec_outward(void)
{
    /* 1/3: the two bounds are one unit of the 18th digit apart */
    QDecIv third = qd_div(pt(1, 0), pt(3, 0));
    CHECK_DEC(third.lo, 333333333333333333LL, -18);
    CHECK_DEC(third.hi, 333333333333333334LL, -18);
    QDecIv mthird = qd_div(pt(-1, 0), pt(3, 0));
    CHECK_DEC(mthird.lo, -333333333333333334LL, -18);
    CHECK_DEC(mthird.hi, -333333333333333333LL, -18);
    /* a product of 36 digits */
    QDec a = { 123456789012345678LL, -17 };
    QDecIv sq = qd_mul(qd_point(a), qd_point(a));
    i128 exact = (i128) a.m * a.m, unit = 1;   /* 35 digits, × 10^-34 */
    CHECK(qd_cmp(sq.lo, sq.hi) < 0);
    CHECK(sq.lo.e == sq.hi.e && sq.hi.m - sq.lo.m == 1);
    for (int k = -34; k < sq.lo.e; k++) unit *= 10;
    CHECK((i128) sq.lo.m * unit < exact && exact < (i128) sq.hi.m * unit);
    /* a sum of a large and a small value loses digits of the small value, and stays sound */
    QDecIv big = qd_add(pt(1, 0), pt(1, -30));
    CHECK(eq(big.lo, num(1, 0)));
    CHECK_DEC(big.hi, E17 + 1, -17);
    QDecIv less = qd_sub(pt(1, 0), pt(1, -30));
    CHECK_DEC(less.lo, E18 - 1, -18);
    CHECK(eq(less.hi, num(1, 0)));
    QDecIv far = qd_add(pt(1, 0), pt(-1, -300));
    CHECK_DEC(far.lo, E18 - 1, -18);
    CHECK(eq(far.hi, num(1, 0)));
    /* a sum that cancels is exact */
    QDecIv c = qd_sub(qd_point((QDec) { 123456789012345678LL, -17 }), qd_point((QDec) { 123456789012345677LL, -17 }));
    CHECK(eq(c.lo, c.hi) && eq(c.lo, num(1, -17)));
    /* a quotient by a range with 0 in it has no bound */
    QDecIv top = qd_div(pt(1, 0), ivd(num(-1, 0), num(1, 0)));
    CHECK(top.lo.m == Q_NINF && top.hi.m == Q_INF);
    QDecIv top0 = qd_div(pt(1, 0), ivd(num(0, 0), num(1, 0)));
    CHECK(top0.lo.m == Q_NINF && top0.hi.m == Q_INF);
    /* the infinities */
    QDecIv h = qd_mul(ivd(num(0, 0), qd_inf()), pt(2, 0));
    CHECK(eq(h.lo, num(0, 0)) && h.hi.m == Q_INF);
    QDecIv d = qd_div(ivd(num(1, 0), qd_inf()), ivd(num(1, 0), qd_inf()));
    CHECK(eq(d.lo, num(0, 0)) && d.hi.m == Q_INF);
}

/* Random operations: the result contains the exact answer, and its width is
 * at most two units of the 18th digit of the larger bound. */
void test_dec_property(void)
{
    uint64_t st = 28;
    for (int i = 0; i < 20000; i++) {
        int64_t x = t_range(&st, -1000000000, 1000000000), y = t_range(&st, -1000000000, 1000000000);
        int sx = (int) t_range(&st, -30, 5), sy = (int) t_range(&st, -30, 5);
        QDecIv a = qd_of_fixed(qi_point(x), sx), b = qd_of_fixed(qi_point(y), sy);
        /* the product: exact in quanta of 10^(sx + sy) */
        QDecIv p = qd_mul(a, b);
        QInterval pq = qd_to_fixed(p, sx + sy);
        CHECK(pq.lo == pq.hi && pq.lo == x * y);
        /* the sum: exact in quanta of the finer scale while it fits (10^9 × 10^20 fits an i128) */
        const int fine = sx < sy ? sx : sy;
        QDecIv s = qd_add(a, b);
        if (sx - fine <= 20 && sy - fine <= 20) {
            i128 sum = (i128) x, sy128 = (i128) y;
            for (int k = sx; k > fine; k--) sum *= 10;
            for (int k = sy; k > fine; k--) sy128 *= 10;
            sum += sy128;
            if (sum > -(i128) 900000000000000000LL && sum < (i128) 900000000000000000LL) {
                QInterval sq = qd_to_fixed(s, fine);
                CHECK(sq.lo <= (int64_t) sum && (int64_t) sum <= sq.hi);
            }
        }
        CHECK(qd_cmp(s.lo, s.hi) <= 0);
        /* the quotient: q × b contains a */
        if (y) {
            QDecIv q = qd_div(a, b);
            QDecIv back = qd_mul(q, b), m;
            CHECK(qd_meet(back, a, &m) && qd_cmp(back.lo, a.lo) <= 0 && qd_cmp(a.hi, back.hi) <= 0);
            CHECK(q.lo.m == 0 || q.lo.e != q.hi.e || q.hi.m - q.lo.m <= 1);
        }
    }
}

void test_dec_meet_and_strict(void)
{
    /* the meet does not round: a small bound next to a large bound */
    QDecIv a = ivd(num(1, -20), num(1, 0)), b = ivd(num(3, -21), num(5, -1)), m;
    CHECK(qd_meet(a, b, &m));
    CHECK(eq(m.lo, num(1, -20)) && eq(m.hi, num(5, -1)));
    CHECK(!qd_meet(ivd(num(1, 0), num(2, 0)), ivd(num(3, 0), num(4, 0)), &m));
    /* 1 / [10^-20, 1] keeps its upper bound */
    QDecIv r = qd_div(pt(1, 0), a);
    CHECK(eq(r.lo, num(1, 0)) && eq(r.hi, num(1, 20)));
    /* a < b: one unit of the 18th digit of the bound */
    CHECK_DEC(qd_next_down(num(1, 0)), E18 - 1, -18);
    CHECK_DEC(qd_next_up(num(1, 0)), E17 + 1, -17);
    CHECK_DEC(qd_next_down(num(5, 0)), 5 * E17 - 1, -17);
    CHECK_DEC(qd_next_down(num(-1, 0)), -(E17 + 1), -17);
    CHECK_DEC(qd_next_up(num(-1, 0)), -(E18 - 1), -18);
    CHECK_DEC(qd_next_up(num(0, 0)), E17, QD_EMIN);
    CHECK_DEC(qd_next_down(num(0, 0)), -E17, QD_EMIN);
    CHECK(qd_next_up(qd_inf()).m == Q_INF);
}

void test_dec_range(void)
{
    /* the range of the exponent: a magnitude that is too large is no bound on the outward side */
    QDec big = { E17, QD_EMAX - 17 };
    QDecIv p = qd_mul(qd_point(big), qd_point(big));
    CHECK(p.hi.m == Q_INF);
    CHECK_DEC(p.lo, E18 - 1, QD_EMAX);
    QDecIv n = qd_mul(qd_point(big), pt(-1, 0));
    CHECK(eq(n.lo, n.hi));
    QDecIv nn = qd_mul(qd_point(big), qd_point((QDec) { -E17, QD_EMAX - 17 }));
    CHECK(nn.lo.m == Q_NINF);
    CHECK_DEC(nn.hi, -(E18 - 1), QD_EMAX);
    /* a magnitude that is too small is 0 on the inward side and the smallest number on the outward side */
    QDec small = { E17, QD_EMIN };
    QDecIv s = qd_mul(qd_point(small), qd_point(small));
    CHECK(eq(s.lo, num(0, 0)));
    CHECK_DEC(s.hi, E17, QD_EMIN);
    QDecIv sn = qd_mul(qd_point(small), qd_point((QDec) { -E17, QD_EMIN }));
    CHECK_DEC(sn.lo, -E17, QD_EMIN);
    CHECK(eq(sn.hi, num(0, 0)));
    CHECK(qd_iv_valid(s) && qd_iv_valid(sn) && qd_iv_valid(p) && qd_iv_valid(nn));
}

void test_dec_border(void)
{
    /* a fixed value of 19 digits rounds outward by one digit */
    QDecIv v = qd_of_fixed(qi_point(Q_FMAX), 0);
    CHECK(qd_cmp(v.lo, v.hi) < 0);
    CHECK_DEC(v.lo, 922337203685477580LL, 1);
    CHECK_DEC(v.hi, 922337203685477581LL, 1);
    /* back to a fixed scale: outward, to the quanta of the scale */
    QDecIv third = qd_div(pt(1, 0), pt(3, 0));
    QInterval t = qd_to_fixed(third, -3);
    CHECK(t.lo == 333 && t.hi == 334);
    QInterval mt = qd_to_fixed(qd_neg(third), -3);
    CHECK(mt.lo == -334 && mt.hi == -333);
    QInterval exact = qd_to_fixed(pt(25, -1), -3);
    CHECK(exact.lo == 2500 && exact.hi == 2500);
    /* a value below one quantum */
    QInterval small = qd_to_fixed(ivd(num(1, -40), num(2, -40)), -3);
    CHECK(small.lo == 0 && small.hi == 1);
    /* a value too large for the quanta: no bound on the outward side */
    QInterval large = qd_to_fixed(ivd(num(1, 30), num(2, 30)), 0);
    CHECK(large.lo == Q_FMAX && large.hi == Q_INF);
    QInterval top = qd_to_fixed(qd_top(), -3);
    CHECK(top.lo == Q_NINF && top.hi == Q_INF);
}

void test_dec_format(void)
{
    char b[64];
    qd_format(num(1, -17), b, sizeof b);
    CHECK(!strcmp(b, "1e-17"));
    qd_format(num(25, -1), b, sizeof b);
    CHECK(!strcmp(b, "2.5"));
    qd_format(num(-125, -5), b, sizeof b);
    CHECK(!strcmp(b, "-0.00125"));
    qd_format(num(25, 1), b, sizeof b);
    CHECK(!strcmp(b, "250"));
    qd_format(num(0, 0), b, sizeof b);
    CHECK(!strcmp(b, "0"));
    qd_format((QDec) { 333333333333333334LL, -18 }, b, sizeof b);
    CHECK(!strcmp(b, "0.333333333333333334"));
    qd_format(num(12, 30), b, sizeof b);
    CHECK(!strcmp(b, "1.2e31"));
    qd_format_interval(qd_top(), b, sizeof b);
    CHECK(!strcmp(b, "unknown"));
    qd_format_interval(ivd(num(0, 0), qd_inf()), b, sizeof b);
    CHECK(!strcmp(b, ">= 0"));
    qd_format_interval(ivd(num(1, -17), num(2, -17)), b, sizeof b);
    CHECK(!strcmp(b, "1e-17 .. 2e-17"));
}

/* --- the floating cell of the network ------------------------------------------------- */

static QType qty(int length, int time, int scale)
{
    QDim d = qdim_none();
    d.exp[Q_BASE_LENGTH] = (int8_t) length;
    d.exp[Q_BASE_TIME] = (int8_t) time;
    return qtype_make(0, d, (int8_t) scale);
}

/* The law of sat18.quad at a volume of one quantum: most * volume / (volume + half). The product and the sum
 * float, the outflow is a field with the scale of a rate (10^-18 m^3/s). The exact outflow is 10^-17 m^3/s. */
void test_dec_net_law(void)
{
    QNet *net = qn_new();
    QType vol = qty(3, 0, -18), rate = qty(3, -1, -18), most_t = qty(3, -1, -2), half_t = qty(3, 0, -3);
    QType prod = qty(6, -1, 0), sum = qty(3, 0, 0);
    QnCell v, most, half, out, p, s;
    CHECK(qn_cell(net, &vol, qi_point(1), &v) == QN_OK);
    CHECK(qn_cell(net, &most_t, qi_point(1), &most) == QN_OK);
    CHECK(qn_cell(net, &half_t, qi_point(1), &half) == QN_OK);
    CHECK(qn_cell(net, &rate, qi_top(), &out) == QN_OK);
    CHECK(qn_float_cell(net, &prod, &p) == QN_OK);
    CHECK(qn_float_cell(net, &sum, &s) == QN_OK);
    CHECK(qn_is_float(net, p) && !qn_is_float(net, v));
    CHECK(qn_product(net, p, most, v, NULL) == QN_OK);
    CHECK(qn_sum(net, s, v, half, NULL) == QN_OK);
    CHECK(qn_quotient(net, out, p, s, NULL) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    /* the product is exactly 10^-20 m^6/s */
    QDecIv pv = qn_get_dec(net, p);
    CHECK(qd_cmp(pv.lo, pv.hi) == 0 && qd_cmp(pv.lo, num(1, -20)) == 0);
    /* the outflow is within one quantum of the rate cell: 10^-17 is 10 quanta */
    QInterval o = qn_get(net, out);
    CHECK(o.lo >= 9 && o.hi <= 11 && o.lo <= 10 && 10 <= o.hi);
    /* qn_get of a floating cell: rounded outward to the scale of its type */
    QInterval pf = qn_get(net, p);
    CHECK(pf.lo == 0 && pf.hi == 1);
    /* a floating cell takes no stage, and an epoch gives it no bound */
    CHECK(qn_stage(net, p, qi_point(0)) == QN_EDOMAIN);
    CHECK(qn_stage(net, v, qi_point(2)) == QN_OK);
    CHECK(qn_begin_epoch(net) == QN_OK);
    QDecIv again = qn_get_dec(net, p);
    CHECK(again.lo.m == Q_NINF && again.hi.m == Q_INF);
    CHECK(qn_propagate(net) == QN_OK);
    pv = qn_get_dec(net, p);
    CHECK(qd_cmp(pv.lo, num(2, -20)) == 0 && qd_cmp(pv.hi, num(2, -20)) == 0);
    qn_free(net);
}

/* The border in both directions, and a product that narrows its factors */
void test_dec_net_border(void)
{
    QNet *net = qn_new();
    QType len3 = qty(1, 0, -3), area = qty(2, 0, 0), len0 = qty(1, 0, 0);
    QnCell x, y, z, w;
    CHECK(qn_cell(net, &len3, (QInterval) { 0, 10000 }, &x) == QN_OK);   /* x in 0 .. 10 m, in mm */
    CHECK(qn_float_cell(net, &len0, &y) == QN_OK);
    CHECK(qn_float_cell(net, &area, &z) == QN_OK);
    CHECK(qn_cell(net, &len3, qi_top(), &w) == QN_OK);
    CHECK(qn_product(net, z, x, y, NULL) == QN_OK);                       /* z = x * y */
    CHECK(qn_equal(net, w, y, NULL) == QN_OK);                            /* w = y, a fixed copy */
    CHECK(qn_propagate(net) == QN_OK);
    /* z = 2 m^2 and y = 1/3 m: x = z / y = 6 m, exact in mm */
    CHECK(qn_tell_dec(net, z, pt(2, 0)) == QN_OK);
    CHECK(qn_tell_dec(net, y, qd_div(pt(1, 0), pt(3, 0))) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    QInterval xv = qn_get(net, x);
    CHECK(xv.lo == 5999 && xv.hi == 6001);            /* 2 / 0.333...34 .. 2 / 0.333...33, outward to mm */
    /* the fixed copy of y gets 1/3 m outward to mm */
    QInterval wv = qn_get(net, w);
    CHECK(wv.lo == 333 && wv.hi == 334);
    /* a fixed cell into a floating cell is exact: x is now 6 m and y 1/3 m, so z is 2 .. 2.00000000000000001 */
    QDecIv zv = qn_get_dec(net, z);
    CHECK(qd_cmp(zv.lo, num(2, 0)) == 0 && qd_cmp(zv.hi, num(2, 0)) == 0);
    qn_free(net);
}

/* a < b: a fixed cell loses one quantum, a floating cell one unit of the 18th digit */
void test_dec_net_strict(void)
{
    QNet *net = qn_new();
    QType t3 = qty(1, 0, -3), t0 = qty(1, 0, 0);
    QnCell a, b, f, g;
    CHECK(qn_cell(net, &t3, qi_top(), &a) == QN_OK);
    CHECK(qn_cell(net, &t3, qi_top(), &b) == QN_OK);
    CHECK(qn_float_cell(net, &t0, &f) == QN_OK);
    CHECK(qn_float_cell(net, &t0, &g) == QN_OK);
    CHECK(qn_less_equal(net, a, f, true, NULL) == QN_OK);    /* a < f */
    CHECK(qn_less_equal(net, f, b, true, NULL) == QN_OK);    /* f < b */
    CHECK(qn_less_equal(net, g, f, true, NULL) == QN_OK);    /* g < f */
    CHECK(qn_propagate(net) == QN_OK);
    CHECK(qn_tell_dec(net, f, pt(1, 0)) == QN_OK);           /* f = 1 m */
    CHECK(qn_propagate(net) == QN_OK);
    CHECK_I64(qn_get(net, a).hi, 999);                       /* a < 1 m: at most 999 mm */
    CHECK_I64(qn_get(net, b).lo, 1001);
    QDecIv gv = qn_get_dec(net, g);
    CHECK_DEC(gv.hi, E18 - 1, -18);                          /* g < 1: at most 0.999999999999999999 */
    /* a fixed bound that is not a whole quantum: a < 1.0005 m is at most 1000 mm */
    QNet *n2 = qn_new();
    QnCell c, h;
    CHECK(qn_cell(n2, &t3, qi_top(), &c) == QN_OK);
    CHECK(qn_float_cell(n2, &t0, &h) == QN_OK);
    CHECK(qn_less_equal(n2, c, h, true, NULL) == QN_OK);
    CHECK(qn_tell_dec(n2, h, pt(10005, -4)) == QN_OK);
    CHECK(qn_propagate(n2) == QN_OK);
    CHECK_I64(qn_get(n2, c).hi, 1000);
    qn_free(n2);
    qn_free(net);
}

/* A condition on a floating cell: a sign range */
void test_dec_net_reify(void)
{
    QNet *net = qn_new();
    QType t0 = qty(1, 0, 0);
    QnCell d, b, e, c;
    CHECK(qn_float_cell(net, &t0, &d) == QN_OK);
    CHECK(qn_set_cell(net, 1, 2, 3, &b) == QN_OK);
    CHECK(qn_float_cell(net, &t0, &e) == QN_OK);
    CHECK(qn_set_cell(net, 1, 2, 3, &c) == QN_OK);
    CHECK(qn_reify_in(net, b, d, (QInterval) { Q_NINF, -1 }) == QN_OK);    /* b <=> d < 0 */
    CHECK(qn_reify_in(net, c, e, (QInterval) { 1, Q_INF }) == QN_OK);      /* c <=> e > 0 */
    CHECK(qn_reify_in(net, c, e, (QInterval) { 2, Q_INF }) == QN_EVALUE);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK(qn_get_set(net, b) == 3);
    /* a value just below zero is below zero */
    CHECK(qn_tell_dec(net, d, (QDecIv) { num(-2, -300), num(-1, -300) }) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK(qn_get_set(net, b) == 2);
    /* false: e is at most 0 */
    CHECK(qn_tell_set(net, c, 1) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    QDecIv ev = qn_get_dec(net, e);
    CHECK(ev.lo.m == Q_NINF && qd_cmp(ev.hi, num(0, 0)) == 0);
    qn_free(net);
}

/* A one-way propagator into a fixed cell and into a floating cell */
void test_dec_net_compute(void)
{
    QNet *net = qn_new();
    QType t3 = qty(1, 0, -3), t0 = qty(1, 0, 0);
    QnCell x, y, f, z;
    CHECK(qn_cell(net, &t3, qi_point(1000), &x) == QN_OK);
    CHECK(qn_cell(net, &t3, qi_point(3000), &y) == QN_OK);
    CHECK(qn_float_cell(net, &t0, &f) == QN_OK);
    QType ratio = qtype_make(0, qdim_none(), -6);
    CHECK(qn_cell(net, &ratio, qi_top(), &z) == QN_OK);
    CHECK(qn_compute(net, QN_DIVIDE, f, x, y, NULL) == QN_ETYPE);           /* the dimensions do not fit */
    QType r0 = qtype_make(0, qdim_none(), 0);
    QnCell q;
    CHECK(qn_float_cell(net, &r0, &q) == QN_OK);
    CHECK(qn_compute(net, QN_DIVIDE, q, x, y, NULL) == QN_OK);              /* q = 1/3, floating */
    CHECK(qn_compute(net, QN_COPY, z, q, q, NULL) == QN_OK);                /* z = q in 10^-6 */
    CHECK(qn_propagate(net) == QN_OK);
    QDecIv qv = qn_get_dec(net, q);
    CHECK_DEC(qv.lo, 333333333333333333LL, -18);
    QInterval zv = qn_get(net, z);
    CHECK(zv.lo == 333333 && zv.hi == 333334);
    (void) f;
    qn_free(net);
}

/* --- a second form of the arithmetic, in __int128, as a reference ------------------------------ */

/* The arithmetic of src/decimal.c works in 64 bits where it can. This is
 * the first form of it: the exact value in __int128, then a rounding. Two
 * correct forms give the same bits. */
static i128 ref_p10(int k)
{
    i128 v = 1;
    while (k-- > 0) v *= 10;
    return v;
}

static int ref_digits(i128 a)
{
    int d = 1;
    while (d < 39 && a >= ref_p10(d)) d++;
    return d;
}

/* v × 10^e, or with `inexact` the value truncated toward zero, rounded by dir */
static QDec ref_round(i128 v, int64_t e, bool inexact, int dir)
{
    if (v == 0) return qd_zero();
    const bool neg = v < 0;
    i128 a = neg ? -v : v;
    if (a >= (i128) E18) {
        const int d = ref_digits(a) - 18;
        inexact |= a % ref_p10(d) != 0;
        a /= ref_p10(d);
        e += d;
    } else if (a < (i128) E17) {
        const int d = 18 - ref_digits(a);
        a *= ref_p10(d);
        e -= d;
    }
    if (inexact && ((dir < 0 && neg) || (dir > 0 && !neg)) && ++a == (i128) E18) {
        a = E17;
        e++;
    }
    return (QDec) { neg ? -(int64_t) a : (int64_t) a, (int32_t) e };
}

static QDec ref_add(QDec a, QDec b, int dir)
{
    if (a.e < b.e) {
        QDec t = a;
        a = b;
        b = t;
    }
    const int64_t d = (int64_t) a.e - b.e;
    if (d <= 18) return ref_round((i128) a.m * ref_p10((int) d) + b.m, b.e, false, dir);
    int64_t w;
    i128 v;
    if (d <= 37) {
        w = (int64_t) b.e + 18;
        v = (i128) a.m * ref_p10((int) d - 18);
    } else {
        w = (int64_t) a.e - 19;
        v = (i128) a.m * ref_p10(19);
    }
    if ((v < 0) != (b.m < 0)) v += v < 0 ? 1 : -1;
    return ref_round(v, w, true, dir);
}

static QDec ref_mul(QDec a, QDec b, int dir) { return ref_round((i128) a.m * b.m, (int64_t) a.e + b.e, false, dir); }

static QDec ref_div(QDec a, QDec b, int dir)
{
    const i128 n = (i128) a.m * ref_p10(19);
    return ref_round(n / b.m, (int64_t) a.e - b.e - 19, n % b.m != 0, dir);
}

static QDec random_dec(uint64_t *st)
{
    int64_t m;
    switch (t_rand(st) % 4) {
    case 0: m = E17; break;                                           /* the edges of the mantissa */
    case 1: m = E18 - 1; break;
    default: m = t_range(st, E17, E18 - 1); break;
    }
    if (t_rand(st) % 2) m = -m;
    return (QDec) { m, (int32_t) t_range(st, -60, 60) };
}

static bool same_dec(QDec a, QDec b) { return a.m == b.m && a.e == b.e; }

void test_dec_reference(void)
{
    uint64_t st = 0xd3c;
    for (int i = 0; i < 200000; i++) {
        const QDec a = random_dec(&st), b = random_dec(&st);
        const QDecIv pa = qd_point(a), pb = qd_point(b);
        const QDecIv s = qd_add(pa, pb), p = qd_mul(pa, pb), q = qd_div(pa, pb);
        CHECK(same_dec(s.lo, ref_add(a, b, -1)) && same_dec(s.hi, ref_add(a, b, 1)));
        CHECK(same_dec(p.lo, ref_mul(a, b, -1)) && same_dec(p.hi, ref_mul(a, b, 1)));
        CHECK(same_dec(q.lo, ref_div(a, b, -1)) && same_dec(q.hi, ref_div(a, b, 1)));
        /* intervals: each corner, against the hull of the reference corners */
        const QDec c = random_dec(&st), d = random_dec(&st);
        const QDecIv ia = qd_cmp(a, c) <= 0 ? (QDecIv) { a, c } : (QDecIv) { c, a };
        const QDecIv ib = qd_cmp(b, d) <= 0 ? (QDecIv) { b, d } : (QDecIv) { d, b };
        const QDecIv im = qd_mul(ia, ib);
        QDec lo = ref_mul(ia.lo, ib.lo, -1), hi = ref_mul(ia.lo, ib.lo, 1);
        const QDec xs[2] = { ia.lo, ia.hi }, ys[2] = { ib.lo, ib.hi };
        for (int x = 0; x < 2; x++)
            for (int y = 0; y < 2; y++) {
                if (qd_cmp(ref_mul(xs[x], ys[y], -1), lo) < 0) lo = ref_mul(xs[x], ys[y], -1);
                if (qd_cmp(ref_mul(xs[x], ys[y], 1), hi) > 0) hi = ref_mul(xs[x], ys[y], 1);
            }
        CHECK(same_dec(im.lo, lo) && same_dec(im.hi, hi));
        if (qd_sign(ib.lo) == qd_sign(ib.hi)) {
            const QDecIv iq = qd_div(ia, ib);
            lo = ref_div(ia.lo, ib.lo, -1);
            hi = ref_div(ia.lo, ib.lo, 1);
            for (int x = 0; x < 2; x++)
                for (int y = 0; y < 2; y++) {
                    if (qd_cmp(ref_div(xs[x], ys[y], -1), lo) < 0) lo = ref_div(xs[x], ys[y], -1);
                    if (qd_cmp(ref_div(xs[x], ys[y], 1), hi) > 0) hi = ref_div(xs[x], ys[y], 1);
                }
            CHECK(same_dec(iq.lo, lo) && same_dec(iq.hi, hi));
        }
        const QDecIv is = qd_add(ia, ib);
        CHECK(same_dec(is.lo, ref_add(ia.lo, ib.lo, -1)) && same_dec(is.hi, ref_add(ia.hi, ib.hi, 1)));
    }
}
