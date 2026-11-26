#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quad/kernels.h"
#include "quad/world.h"
#include "test.h"

/* native.rate: a kernel that moves a stock at the rate of a cell
 * (docs/adr/0020). These worlds come from the C API. tests/test_elab.c has
 * the same kernel from source. */

#define OK(x) CHECK((x) == QW_OK)
#define TICKS(seconds) ((int64_t) (seconds) * 1000000)

static const QInterval ANY = { Q_NINF, Q_INF };

/* A tank that leaks: the outflow is volume / empties. The volume is in
 * mm^3 (scale -9), the outflow in the same for each second, and the time
 * constant `empties` in seconds. */
static QWorld *tank(double volume_m3, int64_t empties_s, int64_t tol_e9, QkKernel **kernel)
{
    QWorld *w = qw_new(1, -6);
    QwKind volume, flow, time, ratio;
    QwPhen p;
    QnCell v, f, e;
    OK(qw_kind(w, "volume", "m^3", -9, true, &volume));
    OK(qw_kind(w, "flow", "m^3/s", -9, false, &flow));
    OK(qw_kind(w, "time", "s", -6, false, &time));
    OK(qw_kind(w, "ratio", "", -9, false, &ratio));
    OK(qw_phenomenon(w, "tank", &p));
    OK(qw_cell(w, "tank.volume", volume, qi_point((int64_t) llround(volume_m3 * 1e9)), &v));
    OK(qw_cell(w, "tank.empties", time, qi_point(TICKS(empties_s)), &e));
    OK(qw_derived_cell(w, "tank.outflow", flow, qi_top(), &f));
    OK(qw_cell(w, "tank.tolerance", ratio, qi_point(tol_e9), NULL));
    CHECK(qn_quotient(qw_net(w), f, v, e, NULL) == QN_OK);
    const QkSlot slots[] = {
        { "outflow", QK_IN, "m^3/s", -9, ANY },
        { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "volume", QK_STOCK, "m^3", -9, ANY },
    };
    const QkRateTransfer leak = { "leak", 0, 1, 2, QK_NONE, QK_NONE };
    *kernel = qk_rate_new(slots, 3, &leak, 1);
    CHECK(*kernel != NULL);
    if (*kernel) OK(qw_attach(w, p, *kernel));
    return w;
}

static double volume_of(QWorld *w) { return (double) qw_get(w, "tank.volume").lo * 1e-9; }

/* A rate in proportion to its stock: the result follows the exponential
 * within the tolerance, and the step becomes tolerance × time constant. */
void test_rate_decay(void)
{
    QkKernel *k;
    QWorld *w = tank(2.0, 600, 10000000, &k);          /* 2 m^3, 600 s, 1 % */
    if (k) {
        for (int t = 600; t <= 3000; t += 600) {
            OK(qw_run(w, TICKS(t)));
            double exact = 2.0 * exp(-(double) t / 600.0), got = volume_of(w);
            /* the error of the explicit method grows with the number of time constants */
            CHECK(fabs(got - exact) <= 0.01 * (t / 600) * exact);
            CHECK(got > 0 && got < exact);                                 /* explicit: it leaks a little too fast */
        }
        /* about 100 steps for each time constant, and the short steps at the start */
        uint64_t steps = qw_boundaries(w);
        CHECK(steps > 450 && steps < 620);
        /* at each later time, one step is 1 % of 600 s */
        uint64_t before = qw_boundaries(w);
        OK(qw_run(w, TICKS(3060)));
        CHECK(qw_boundaries(w) - before >= 10 && qw_boundaries(w) - before <= 11);
        /* a smaller tolerance gives a smaller error */
        QkKernel *k2;
        QWorld *fine = tank(2.0, 600, 1000000, &k2);                       /* 0.1 % */
        OK(qw_run(fine, TICKS(600)));
        OK(qw_run(w, TICKS(3060)));
        double exact = 2.0 * exp(-1.0);
        CHECK(fabs(volume_of(fine) - exact) <= 0.001 * exact);
        qw_free(fine);
        qk_rate_free(k2);
    }
    qw_free(w);
    qk_rate_free(k);
}

/* The tank never goes below zero, and a run has the same hash each time. */
void test_rate_decay_long(void)
{
    QkKernel *k, *k2;
    QWorld *w = tank(0.001, 60, 50000000, &k), *again = tank(0.001, 60, 50000000, &k2);     /* 1 litre, 60 s, 5 % */
    for (int t = 60; t <= 3600; t += 60) {
        OK(qw_run(w, TICKS(t)));
        OK(qw_run(again, TICKS(t)));
        CHECK(qw_get(w, "tank.volume").lo >= 0);
        CHECK(qw_hash(w) == qw_hash(again));
    }
    CHECK(qw_get(w, "tank.volume").lo < 100);          /* 60 time constants: less than 100 mm^3 */
    qw_free(w);
    qw_free(again);
    qk_rate_free(k);
    qk_rate_free(k2);
}

/* A heater and two rooms. power: a constant rate from outside into a.
 * flow: a rate between a and b that a law gives from their difference. */
typedef struct { QWorld *w; QkKernel *k; QnCell a, b, power; } Rooms;

static Rooms rooms(int64_t power_mw, int64_t per_s_e9)
{
    Rooms r = { qw_new(7, -6), NULL, 0, 0, 0 };
    QWorld *w = r.w;
    QwKind energy, gap, powerk, rate, ratio;
    QwPhen pa, pb, mover;
    QnCell diff, k, flow;
    OK(qw_kind(w, "energy", "J", -3, true, &energy));
    OK(qw_kind(w, "power", "W", -3, false, &powerk));
    OK(qw_anonymous_kind(w, "J", -3, &gap));
    OK(qw_kind(w, "rate", "s^-1", -9, false, &rate));
    OK(qw_kind(w, "ratio", "", -9, false, &ratio));
    OK(qw_phenomenon(w, "a", &pa));
    OK(qw_phenomenon(w, "b", &pb));
    OK(qw_phenomenon(w, "mover", &mover));
    OK(qw_cell(w, "a.energy", energy, qi_point(5000000), &r.a));       /* 5000 J */
    OK(qw_cell(w, "b.energy", energy, qi_point(1000000), &r.b));       /* 1000 J */
    OK(qw_cell(w, "mover.power", powerk, qi_point(power_mw), &r.power));
    OK(qw_cell(w, "mover.k", rate, qi_point(per_s_e9), &k));
    OK(qw_derived_cell(w, "mover.diff", gap, qi_top(), &diff));
    OK(qw_derived_cell(w, "mover.flow", powerk, qi_top(), &flow));
    OK(qw_cell(w, "mover.tolerance", ratio, qi_point(10000000), NULL));
    OK(qw_connect(w, mover, "hot", "a"));
    OK(qw_connect(w, mover, "cold", "b"));
    CHECK(qn_difference(qw_net(w), diff, r.a, r.b, NULL) == QN_OK);    /* diff = a - b */
    CHECK(qn_product(qw_net(w), flow, k, diff, NULL) == QN_OK);        /* flow = k × diff */
    const QkSlot slots[] = {
        { "power", QK_IN, "W", -3, ANY },
        { "flow", QK_IN, "W", -3, ANY },
        { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "hot.energy", QK_LINK, "J", -3, ANY },
        { "cold.energy", QK_LINK, "J", -3, ANY },
    };
    const QkRateTransfer moves[] = {
        { "heat", 0, 2, QK_NONE, 3, QK_NONE },          /* from outside into a */
        { "level", 1, 2, 3, 4, QK_NONE },               /* from a to b */
    };
    r.k = qk_rate_new(slots, 5, moves, 2);
    CHECK(r.k != NULL);
    if (r.k) {
        OK(qw_attach(w, mover, r.k));
        OK(qw_adopt_kernel(w, r.k, qk_rate_free));     /* the world frees the kernel */
    }
    return r;
}

/* A constant rate is exact at each time, with steps of any length. The sum
 * of the two stocks changes only by what comes from outside. */
void test_rate_constant_and_conserved(void)
{
    Rooms r = rooms(1500000, 2000000);                 /* 1500 W, and 0.002 for each second (500 s) */
    QWorld *w = r.w;
    if (r.k) {
        const int times[] = { 1, 7, 60, 61, 500, 2000, 10000 };
        for (size_t i = 0; i < sizeof times / sizeof times[0]; i++) {
            OK(qw_run(w, TICKS(times[i])));
            int64_t sum = qw_get(w, "a.energy").lo + qw_get(w, "b.energy").lo;
            CHECK_I64(sum, 6000000 + (int64_t) 1500000 * times[i]);        /* 6000 J + 1500 J for each second */
        }
        /* the two rooms come to the same level: a is above b by power / (2 k) = 375000 J */
        int64_t gap = qw_get(w, "a.energy").lo - qw_get(w, "b.energy").lo;
        CHECK(llabs(gap - 375000000) <= 3750000);
    }
    qw_free(w);

    /* with no heater, the transfer between the rooms conserves the sum exactly, and it turns around with the sign */
    r = rooms(0, 2000000);
    w = r.w;
    if (r.k) {
        OK(qw_run(w, TICKS(250)));
        CHECK_I64(qw_get(w, "a.energy").lo + qw_get(w, "b.energy").lo, 6000000);
        CHECK(qw_get(w, "a.energy").lo < 5000000 && qw_get(w, "b.energy").lo > 1000000);
        /* an input makes b the fuller one: the rate is negative, and the quantity goes from b to a */
        OK(qw_input(w, "mover.k", qi_point(-2000000)));
        int64_t a0 = qw_get(w, "a.energy").lo;
        OK(qw_run(w, TICKS(260)));
        CHECK(qw_get(w, "a.energy").lo > a0);
        CHECK_I64(qw_get(w, "a.energy").lo + qw_get(w, "b.energy").lo, 6000000);
    }
    qw_free(w);
}

/* A rate that is too small for one quantum in a step still moves the right
 * amount over time: the kernel keeps the rest. */
void test_rate_carry(void)
{
    /* 1 mW into a stock of whole joules, with short steps from a second kernel-free input schedule */
    QWorld *w = qw_new(1, -6);
    QwKind energy, powerk, ratio;
    QwPhen p;
    OK(qw_kind(w, "energy", "J", 0, true, &energy));
    OK(qw_kind(w, "power", "W", -3, false, &powerk));
    OK(qw_kind(w, "ratio", "", -9, false, &ratio));
    OK(qw_phenomenon(w, "p", &p));
    OK(qw_cell(w, "p.energy", energy, qi_point(0), NULL));
    OK(qw_cell(w, "p.power", powerk, qi_point(1), NULL));              /* 1 mW */
    OK(qw_cell(w, "p.tolerance", ratio, qi_point(10000000), NULL));
    const QkSlot slots[] = {
        { "power", QK_IN, "W", -3, ANY },
        { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "energy", QK_STOCK, "J", 0, ANY },
    };
    const QkRateTransfer in = { "in", 0, 1, QK_NONE, 2, QK_NONE };
    QkKernel *k = qk_rate_new(slots, 3, &in, 1);
    CHECK(k != NULL);
    if (k) {
        OK(qw_attach(w, p, k));
        for (int t = 1; t <= 5000; t += 357) OK(qw_run(w, TICKS(t)));     /* many stops, each below one joule */
        OK(qw_run(w, TICKS(5000)));
        CHECK_I64(qw_get(w, "p.energy").lo, 5);                            /* 1 mW × 5000 s */
        OK(qw_run(w, TICKS(5999)));
        CHECK_I64(qw_get(w, "p.energy").lo, 5);
        OK(qw_run(w, TICKS(6000)));
        CHECK_I64(qw_get(w, "p.energy").lo, 6);
    }
    qw_free(w);
    qk_rate_free(k);
}

/* A tap and a leak on one tank: the level comes to inflow × empties and
 * stays there. Near the balance each rate changes little, so the rule of the
 * tolerance alone gives steps longer than the time constant, and the level
 * goes above and below the balance. The kernel sees the outflow go up and
 * down in turn and caps the step. */
void test_rate_balance(void)
{
    QWorld *w = qw_new(1, -6);
    QwKind volume, flow, time, ratio;
    QwPhen p;
    QnCell v, f, e;
    OK(qw_kind(w, "volume", "m^3", -9, true, &volume));
    OK(qw_kind(w, "flow", "m^3/s", -15, false, &flow));
    OK(qw_kind(w, "time", "s", -6, false, &time));
    OK(qw_kind(w, "ratio", "", -9, false, &ratio));
    OK(qw_phenomenon(w, "tank", &p));
    OK(qw_cell(w, "tank.volume", volume, qi_point(0), &v));
    OK(qw_cell(w, "tank.empties", time, qi_point(TICKS(100)), &e));
    OK(qw_cell(w, "tank.inflow", flow, qi_point(2000000000000), NULL));       /* 0.002 m^3/s */
    OK(qw_derived_cell(w, "tank.outflow", flow, qi_top(), &f));
    OK(qw_cell(w, "tank.tolerance", ratio, qi_point(10000000), NULL));
    CHECK(qn_quotient(qw_net(w), f, v, e, NULL) == QN_OK);
    const QkSlot slots[] = {
        { "inflow", QK_IN, "m^3/s", -15, ANY },
        { "outflow", QK_IN, "m^3/s", -15, ANY },
        { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "volume", QK_STOCK, "m^3", -9, ANY },
    };
    const QkRateTransfer moves[] = { { "tap", 0, 2, QK_NONE, 3, QK_NONE }, { "leak", 1, 2, 3, QK_NONE, QK_NONE } };
    QkKernel *k = qk_rate_new(slots, 4, moves, 2);
    CHECK(k != NULL);
    if (k) {
        OK(qw_attach(w, p, k));
        OK(qw_adopt_kernel(w, k, qk_rate_free));
        /* one long run, with no stop that could hide a long step */
        OK(qw_run(w, TICKS(2000)));                                    /* 20 time constants */
        CHECK(llabs(qw_get(w, "tank.volume").lo - 200000000) <= 200000);       /* 0.2 m^3, within 0.1 % */
        uint64_t steps = qw_boundaries(w);
        OK(qw_run(w, TICKS(100000)));                                  /* 1000 time constants */
        CHECK(llabs(qw_get(w, "tank.volume").lo - 200000000) <= 20);
        /* at the balance, a step stays near the time constant: it does not grow, and it does not collapse */
        uint64_t more = qw_boundaries(w) - steps;
        CHECK(more > 400 && more < 6000);
    }
    qw_free(w);
}

/* A rate with no bound stops the run, and the message names the transfer.
 * A range uses its middle. */
void test_rate_unknown(void)
{
    Rooms r = rooms(1000, 0);
    QWorld *w = r.w;
    if (r.k) {
        OK(qw_input(w, "mover.power", (QInterval) { 1000, 3000 }));         /* 1 W to 3 W: the middle is 2 W */
        OK(qw_run(w, TICKS(100)));
        CHECK_I64(qw_get(w, "a.energy").lo, 5000000 + 200000);
        OK(qw_input(w, "mover.power", (QInterval) { 0, Q_INF }));
        CHECK(qw_run(w, TICKS(200)) == QW_EKERNEL);
        CHECK(strstr(qw_error(w), "the rate of the interaction heat has no bound") != NULL);
    }
    qw_free(w);
}

/* The contract: what qk_rate_new refuses. */
void test_rate_contract(void)
{
    const QkSlot slots[] = {
        { "power", QK_IN, "W", -3, ANY },
        { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "energy", QK_STOCK, "J", 0, ANY },
    };
    const QkRateTransfer good = { "in", 0, 1, QK_NONE, 2, QK_NONE };
    QkKernel *k = qk_rate_new(slots, 3, &good, 1);
    CHECK(k != NULL);
    if (k) {
        CHECK(!strcmp(k->name, "native.rate") && k->nslots == 3 && k->ntransfers == 1);
        CHECK(!k->transfers[0].conserved && k->transfers[0].from == QK_NONE && k->transfers[0].to == 2);
        CHECK((k->flags & QK_EVOLVE) && (k->flags & QK_PORTABLE) && !(k->flags & QK_STATELESS));
        CHECK(k->save && k->restore);
    }
    qk_rate_free(k);
    const QkRateTransfer both = { "move", 0, 1, 2, 2, QK_NONE };
    k = qk_rate_new(slots, 3, &both, 1);
    CHECK(k && k->transfers[0].conserved);
    qk_rate_free(k);
    const QkRateTransfer bad[] = {
        { "none", 0, 1, QK_NONE, QK_NONE, QK_NONE },    /* no stock */
        { "rate", 3, 1, QK_NONE, 2, QK_NONE },          /* the rate is no slot */
        { "tol", 0, 9, QK_NONE, 2, QK_NONE },           /* the tolerance is no slot */
        { "stock", 0, 1, 2, 5, QK_NONE },               /* the sink is no slot */
        { "from", 0, 1, 7, 2, QK_NONE },                /* the source is no slot */
        { "role", 0, 2, QK_NONE, 2, QK_NONE },          /* the tolerance is a stock */
        { "ratio", 0, 1, QK_NONE, 2, 3 },               /* the ratio is no slot */
        { "ratio", 0, 1, QK_NONE, 2, 2 },               /* the ratio is a stock */
    };
    const QkRateTransfer flow = { "flow", 0, 1, QK_NONE, 2, 1 };            /* a ratio that the kernel reads */
    k = qk_rate_new(slots, 3, &flow, 1);
    CHECK(k != NULL);
    qk_rate_free(k);
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) CHECK(qk_rate_new(slots, 3, &bad[i], 1) == NULL);
    CHECK(qk_rate_new(slots, 0, &good, 1) == NULL);
    CHECK(qk_rate_new(slots, 3, &good, 0) == NULL);
    qk_rate_free(NULL);
}

/* --- a reaction: one rate, and a ratio for each flow (docs/adr/0021 section 7) ------------------------ */

/* A fire: wood in mg (scale -6), heat in mJ (scale -3). The wood burns at
 * wood / life, and each kilogram gives `heating` J. The flow of the fuel has
 * the ratio 1, and the flow of the heat has the ratio `heating`. */
static QWorld *fire(int64_t wood_mg, int64_t life_s, int64_t heating_mJ_kg, QkKernel **kernel)
{
    QWorld *w = qw_new(1, -6);
    QwKind mass, energy, burn, time, ratio, per;
    QwPhen p;
    QnCell m, b, l;
    OK(qw_kind(w, "mass", "kg", -6, true, &mass));
    OK(qw_kind(w, "energy", "J", -3, true, &energy));
    OK(qw_kind(w, "burn", "kg/s", -12, false, &burn));
    OK(qw_kind(w, "time", "s", -6, false, &time));
    OK(qw_kind(w, "ratio", "", -9, false, &ratio));
    OK(qw_kind(w, "per", "J/kg", -3, false, &per));
    OK(qw_phenomenon(w, "fire", &p));
    OK(qw_cell(w, "fire.wood", mass, qi_point(wood_mg), &m));
    OK(qw_cell(w, "fire.heat", energy, qi_point(0), NULL));
    OK(qw_cell(w, "fire.life", time, qi_point(TICKS(life_s)), &l));
    OK(qw_derived_cell(w, "fire.burning", burn, qi_top(), &b));
    OK(qw_cell(w, "fire.tolerance", ratio, qi_point(10000000), NULL));
    OK(qw_cell(w, "fire.one", ratio, qi_point(1000000000), NULL));
    OK(qw_cell(w, "fire.heating", per, heating_mJ_kg < 0 ? qi_top() : qi_point(heating_mJ_kg), NULL));
    CHECK(qn_quotient(qw_net(w), b, m, l, NULL) == QN_OK);
    const QkSlot slots[] = {
        { "burning", QK_IN, "kg/s", -12, ANY },
        { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "one", QK_IN, "", -9, ANY },
        { "heating", QK_IN, "J/kg", -3, ANY },
        { "wood", QK_STOCK, "kg", -6, ANY },
        { "heat", QK_STOCK, "J", -3, ANY },
    };
    const QkRateTransfer flows[] = { { "fuel", 0, 1, 4, QK_NONE, 2 }, { "heat", 0, 1, QK_NONE, 5, 3 } };
    *kernel = qk_rate_new(slots, 6, flows, 2);
    CHECK(*kernel != NULL);
    if (*kernel) OK(qw_attach(w, p, *kernel));
    return w;
}

/* The two flows of a reaction keep their ratio at each time of a run: the
 * heat is the wood that burned times the heating, to one quantum of the wood. */
void test_rate_reaction(void)
{
    QkKernel *k;
    const int64_t wood0 = 5000000;                                         /* 5 kg */
    QWorld *w = fire(wood0, 2400, 15000000000, &k);                        /* 15 MJ/kg */
    if (k) {
        CHECK(k->ntransfers == 2 && !k->transfers[0].conserved && k->transfers[0].to == QK_NONE);
        for (int t = 1; t <= 7201; t += 240) {
            OK(qw_run(w, TICKS(t)));
            int64_t burned = wood0 - qw_get(w, "fire.wood").lo, heat = qw_get(w, "fire.heat").lo;
            /* 15 J for each mg. The wood has whole mg, so the heat is at most the heat of one mg more */
            CHECK(heat >= 15000 * burned && heat < 15000 * (burned + 1));
            double exact = (double) wood0 * exp(-(double) t / 2400.0), got = (double) qw_get(w, "fire.wood").lo;
            CHECK(fabs(got - exact) <= 0.03 * exact + 2);
        }
        CHECK(qw_get(w, "fire.wood").lo < wood0 / 15 && qw_get(w, "fire.heat").lo > 69000000000);
    }
    qw_free(w);
    qk_rate_free(k);

    /* a ratio with no value stops the run, with a message */
    w = fire(wood0, 2400, -1, &k);
    if (k) {
        CHECK(qw_run(w, TICKS(10)) == QW_EKERNEL);
        CHECK(strstr(qw_error(w), "the ratio of the interaction heat has no bound") != NULL);
    }
    qw_free(w);
    qk_rate_free(k);

    /* an amount that the arithmetic cannot hold stops the run */
    w = fire(wood0, 2400, 9000000000000000000, &k);
    if (k) {
        OK(qw_input(w, "fire.life", qi_point(1)));                         /* a rate of 5 × 10^18 quanta */
        CHECK(qw_run(w, TICKS(100)) == QW_EKERNEL);
        CHECK(strstr(qw_error(w), "the amount of the interaction heat in one step is too large for the arithmetic of the "
                                  "kernel") != NULL);
    }
    qw_free(w);
    qk_rate_free(k);
}

/* A constant rate with amounts that are whole quanta: each flow is exact at
 * each stop. Then the ratio changes, and the flow follows from that time. */
void test_rate_reaction_exact(void)
{
    QWorld *w = qw_new(1, -6);
    QwKind mass, burn, ratio;
    QwPhen p;
    OK(qw_kind(w, "mass", "kg", -6, true, &mass));
    OK(qw_kind(w, "burn", "kg/s", -12, false, &burn));
    OK(qw_kind(w, "ratio", "", -9, false, &ratio));
    OK(qw_phenomenon(w, "mix", &p));
    OK(qw_cell(w, "mix.a", mass, qi_point(10000000), NULL));
    OK(qw_cell(w, "mix.b", mass, qi_point(0), NULL));
    OK(qw_cell(w, "mix.c", mass, qi_point(0), NULL));
    OK(qw_cell(w, "mix.rate", burn, qi_point(1000000000), NULL));          /* 1 g for each second */
    OK(qw_cell(w, "mix.tolerance", ratio, qi_point(10000000), NULL));
    OK(qw_cell(w, "mix.one", ratio, qi_point(1000000000), NULL));
    OK(qw_cell(w, "mix.part", ratio, qi_point(2500000000), NULL));         /* 2.5 */
    OK(qw_cell(w, "mix.third", ratio, qi_point(333333333), NULL));         /* less than one quantum for each tick */
    const QkSlot slots[] = {
        { "rate", QK_IN, "kg/s", -12, ANY },   { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "one", QK_IN, "", -9, ANY },         { "part", QK_IN, "", -9, ANY },
        { "third", QK_IN, "", -9, ANY },       { "a", QK_STOCK, "kg", -6, ANY },
        { "b", QK_STOCK, "kg", -6, ANY },      { "c", QK_STOCK, "kg", -6, ANY },
    };
    /* a goes to b with the ratio 1, b gets 2.5 more from outside, and c gets a third */
    const QkRateTransfer flows[] = {
        { "use", 0, 1, 5, 6, 2 }, { "make", 0, 1, QK_NONE, 6, 3 }, { "side", 0, 1, QK_NONE, 7, 4 },
    };
    QkKernel *k = qk_rate_new(slots, 8, flows, 3);
    CHECK(k != NULL);
    if (k) {
        CHECK(k->transfers[0].conserved && !k->transfers[1].conserved);
        OK(qw_attach(w, p, k));
        const int times[] = { 1, 2, 3, 10, 17, 250, 1000 };
        for (size_t i = 0; i < sizeof times / sizeof times[0]; i++) {
            int64_t t = times[i];
            OK(qw_run(w, TICKS(t)));
            CHECK_I64(qw_get(w, "mix.a").lo, 10000000 - 1000 * t);
            CHECK_I64(qw_get(w, "mix.b").lo, 3500 * t);
            /* 333.333333 quanta for each second: the part below one quantum stays for the next step */
            CHECK_I64(qw_get(w, "mix.c").lo, t * 333333333 / 1000000);
        }
        /* another ratio from 1000 s */
        OK(qw_input(w, "mix.part", qi_point(500000000)));                  /* 0.5 */
        OK(qw_run(w, TICKS(1100)));
        CHECK_I64(qw_get(w, "mix.b").lo, 3500 * 1000 + 1500 * 100);
        CHECK_I64(qw_get(w, "mix.a").lo, 10000000 - 1000 * 1100);
        /* a ratio below zero moves the quantity in the other direction */
        OK(qw_input(w, "mix.part", qi_point(-1000000000)));
        OK(qw_run(w, TICKS(1200)));
        CHECK_I64(qw_get(w, "mix.b").lo, 3500 * 1000 + 1500 * 100 + 0);
    }
    qw_free(w);
    qk_rate_free(k);
}

/* --- gains (docs/adr/0024) ----------------------------------------------------------------------------- */

/* A tank with a tap and a leak, as in test_rate_balance, and a gain of the
 * leak that the caller gives: 0.01 per second, for a time constant of 100 s.
 * In a world from source the compiler makes the gain from the laws. */
void test_rate_gains(void)
{
    QWorld *w = qw_new(1, -6);
    QwKind volume, flow, time, ratio, per;
    QwPhen p;
    QnCell v, f, e;
    OK(qw_kind(w, "volume", "m^3", -9, true, &volume));
    OK(qw_kind(w, "flow", "m^3/s", -15, false, &flow));
    OK(qw_kind(w, "time", "s", -6, false, &time));
    OK(qw_kind(w, "ratio", "", -9, false, &ratio));
    OK(qw_kind(w, "per", "s^-1", -12, false, &per));
    OK(qw_phenomenon(w, "tank", &p));
    OK(qw_cell(w, "tank.volume", volume, qi_point(0), &v));
    OK(qw_cell(w, "tank.empties", time, qi_point(TICKS(100)), &e));
    OK(qw_cell(w, "tank.inflow", flow, qi_point(0), NULL));
    OK(qw_derived_cell(w, "tank.outflow", flow, qi_top(), &f));
    OK(qw_cell(w, "tank.tolerance", ratio, qi_point(10000000), NULL));
    OK(qw_cell(w, "tank.gain", per, qi_point(10000000000), NULL));            /* 0.01 per second */
    OK(qw_cell(w, "tank.other", per, qi_point(0), NULL));                     /* a second gain, 0 at first */
    CHECK(qn_quotient(qw_net(w), f, v, e, NULL) == QN_OK);
    const QkSlot slots[] = {
        { "inflow", QK_IN, "m^3/s", -15, ANY },
        { "outflow", QK_IN, "m^3/s", -15, ANY },
        { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "volume", QK_STOCK, "m^3", -9, ANY },
        { "gain", QK_IN, "s^-1", -12, ANY },
        { "other", QK_IN, "s^-1", -12, ANY },
    };
    const QkRateTransfer moves[] = { { "tap", 0, 2, QK_NONE, 3, QK_NONE }, { "leak", 1, 2, 3, QK_NONE, QK_NONE } };
    const QkRateGain gains[] = { { 3, 4, QK_NONE, false, false }, { 3, 5, QK_NONE, false, false } };
    const bool guarded[] = { true, true };

    /* a gain is a slot that the kernel reads, and its stock is a stock that a transfer moves */
    const QkRateGain stock_gain[] = { { 3, 3, QK_NONE, false, false } }, far_gain[] = { { 3, 9, QK_NONE, false, false } };
    const QkRateGain no_stock[] = { { 0, 4, QK_NONE, false, false } }, pair_of_none[] = { { 3, QK_NONE, 7, false, false } };
    CHECK(qk_rate_new_gains(slots, 6, moves, 2, stock_gain, 1, guarded) == NULL);
    CHECK(qk_rate_new_gains(slots, 6, moves, 2, far_gain, 1, guarded) == NULL);
    CHECK(qk_rate_new_gains(slots, 6, moves, 2, no_stock, 1, guarded) == NULL);
    CHECK(qk_rate_new_gains(slots, 6, moves, 2, pair_of_none, 1, guarded) == NULL);
    /* a flow has one guard at least: a guarded transfer on a stock with no entry is an error (ADR 0025) */
    CHECK(qk_rate_new_gains(slots, 6, moves, 2, NULL, 0, guarded) == NULL);

    QkKernel *k = qk_rate_new_gains(slots, 6, moves, 2, gains, 2, guarded);
    CHECK(k != NULL);
    if (k) {
        OK(qw_attach(w, p, k));
        OK(qw_adopt_kernel(w, k, qk_rate_free));
        /* a tank at rest: all rates are zero, and a long run needs few steps */
        OK(qw_run(w, TICKS(100000)));
        CHECK_I64(qw_get(w, "tank.volume").lo, 0);
        CHECK(qw_boundaries(w) < 100);
        /* An inflow of 0.002 m^3/s starts. The step after the jump is at most half of the time constant, so
         * the volume after 500 s is near the exact 0.19865 m^3, and not far above the balance (quad-ysx). */
        uint64_t before = qw_boundaries(w);
        OK(qw_input(w, "tank.inflow", qi_point(2000000000000)));
        OK(qw_run(w, TICKS(100500)));
        int64_t at500 = qw_get(w, "tank.volume").lo;
        CHECK(at500 > 196600000 && at500 < 200700000);
        CHECK(qw_boundaries(w) - before >= 10);                                /* 500 s in steps of 50 s at most */
        /* the volume comes to the balance of 0.2 m^3 from below, and it does not pass it */
        int64_t top = at500;
        for (int t = 100600; t <= 110000; t += 100) {
            OK(qw_run(w, TICKS(t)));
            int64_t now = qw_get(w, "tank.volume").lo;
            CHECK(now >= top - 2 && now <= 200000002);
            if (now > top) top = now;
        }
        CHECK(top > 199999000);
        /* at the balance, one long run takes steps of half the time constant: about 2 for each 100 s */
        before = qw_boundaries(w);
        OK(qw_run(w, TICKS(210000)));
        uint64_t steps = qw_boundaries(w) - before;
        CHECK(steps >= 1900 && steps <= 2200);
        CHECK(llabs(qw_get(w, "tank.volume").lo - 200000000) <= 2);
        /* a larger gain gives shorter steps: 0.1 per second is a limit of 5 s */
        OK(qw_input(w, "tank.gain", qi_point(100000000000)));
        before = qw_boundaries(w);
        OK(qw_run(w, TICKS(211000)));
        steps = qw_boundaries(w) - before;
        CHECK(steps >= 195 && steps <= 220);
        /* The sizes of all gains add, and a gain below zero counts with its size: 0.01 and -0.03 per second
         * are a limit of 12.5 s, so 80 steps for each 1000 s. The largest alone gives 60, and the first 20. */
        OK(qw_input(w, "tank.gain", qi_point(10000000000)));
        OK(qw_input(w, "tank.other", qi_point(-30000000000)));
        before = qw_boundaries(w);
        OK(qw_run(w, TICKS(212000)));
        steps = qw_boundaries(w) - before;
        CHECK(steps >= 78 && steps <= 90);
        OK(qw_input(w, "tank.other", qi_point(0)));
        /* a gain with no value gives no limit, and the kernel does not fail */
        OK(qw_input(w, "tank.gain", qi_top()));
        OK(qw_run(w, TICKS(213000)));
    }
    qw_free(w);
}

/* ADR 0025: the answer rate of a stock in a pair is the root of the product
 * of the gains in the two directions, and a gain with no bound makes the
 * kernel watch. Two tanks, and a flow from a to b at the rate a / 100 s. */
void test_rate_pair_gains(void)
{
    const QkSlot slots[] = {
        { "flow", QK_IN, "m^3/s", -15, ANY },      { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "a", QK_STOCK, "m^3", -9, ANY },         { "b", QK_STOCK, "m^3", -9, ANY },
        { "own", QK_IN, "s^-1", -12, ANY },        { "there", QK_IN, "s^-1", -12, ANY },
        { "back", QK_IN, "s^-1", -12, ANY },
    };
    const QkRateTransfer moves[] = { { "pass", 0, 1, 2, 3, QK_NONE } };
    const bool guarded[] = { true };
    /* a: its own gain, and a pair with b. b: no gain */
    const QkRateGain gains[] = { { 2, 4, QK_NONE, false, false }, { 2, 5, 7, false, false }, { 2, 6, 7, true, false },
                                 { 3, QK_NONE, QK_NONE, false, false } };
    /* the gain `there` is 0.04 per second and `back` is 0.01: the root of the product is 0.02. With the own
     * gain of 0.01 the answer rate is 0.03 per second, and the step is 1 / 0.06 = 16.7 s at most */
    for (int loose = 0; loose < 2; loose++) {
        QWorld *w = qw_new(1, -6);
        QwKind volume, flow, time, ratio, per;
        QwPhen p;
        QnCell a, f, e;
        OK(qw_kind(w, "volume", "m^3", -9, true, &volume));
        OK(qw_kind(w, "flow", "m^3/s", -15, false, &flow));
        OK(qw_kind(w, "time", "s", -6, false, &time));
        OK(qw_kind(w, "ratio", "", -9, false, &ratio));
        OK(qw_kind(w, "per", "s^-1", -12, false, &per));
        OK(qw_phenomenon(w, "tank", &p));
        OK(qw_cell(w, "tank.a", volume, qi_point(1000000000), &a));
        OK(qw_cell(w, "tank.b", volume, qi_point(0), NULL));
        OK(qw_cell(w, "tank.empties", time, qi_point(TICKS(100)), &e));
        OK(qw_derived_cell(w, "tank.flow", flow, qi_top(), &f));
        OK(qw_cell(w, "tank.tolerance", ratio, qi_point(900000000), NULL));       /* 90 %: the gains limit the step */
        OK(qw_cell(w, "tank.own", per, qi_point(10000000000), NULL));
        OK(qw_cell(w, "tank.there", per, loose ? qi_top() : qi_point(40000000000), NULL));
        OK(qw_cell(w, "tank.back", per, qi_point(10000000000), NULL));
        CHECK(qn_quotient(qw_net(w), f, a, e, NULL) == QN_OK);
        QkKernel *k = qk_rate_new_gains(slots, 7, moves, 1, gains, 4, guarded);
        CHECK(k != NULL);
        if (k) {
            OK(qw_attach(w, p, k));
            OK(qw_adopt_kernel(w, k, qk_rate_free));
            OK(qw_run(w, TICKS(1000)));
            /* 1000 s in steps of 16.7 s at most: 60 steps at least. A step of 50 s (the own gain alone) gives 20 */
            if (!loose) CHECK(qw_boundaries(w) >= 60 && qw_boundaries(w) < 200);
            /* a gain with no bound gives no limit, and the run is still right: the kernel watches the flow */
            int64_t left = qw_get(w, "tank.a").lo;
            CHECK(left > 0 && left < 1000000);                 /* e^-10 of 1 m^3 is 45 mm^3 */
            CHECK(left + qw_get(w, "tank.b").lo == 1000000000);
        }
        qw_free(w);
    }
}

/* A gain of any scale and size is no problem for the arithmetic (quad-zfr):
 * a sum stops at 4 per tick, and the step is one tick then. */
void test_rate_gain_scales(void)
{
    static const struct { int8_t scale; int64_t value; } cases[] = {
        { 8, 9000000000000000000 }, { 0, 9000000000000000000 }, { -12, 9000000000000000000 }, { -30, 1000000 },
    };
    for (size_t c = 0; c < sizeof cases / sizeof *cases; c++) {
        const QkSlot slots[] = {
            { "inflow", QK_IN, "m^3/s", -15, ANY },
            { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
            { "volume", QK_STOCK, "m^3", -9, ANY },
            { "gain", QK_IN, "s^-1", cases[c].scale, ANY },
        };
        const QkRateTransfer moves[] = { { "tap", 0, 1, QK_NONE, 2, QK_NONE } };
        const QkRateGain gains[] = { { 2, 3, QK_NONE, false, true }, { 2, 3, 5, false, true }, { 2, 3, 5, true, true } };
        const bool guarded[] = { true };
        QWorld *w = qw_new(1, -6);
        QwKind volume, flow, ratio, per;
        QwPhen p;
        OK(qw_kind(w, "volume", "m^3", -9, true, &volume));
        OK(qw_kind(w, "flow", "m^3/s", -15, false, &flow));
        OK(qw_kind(w, "ratio", "", -9, false, &ratio));
        OK(qw_kind(w, "per", "s^-1", cases[c].scale, false, &per));
        OK(qw_phenomenon(w, "tank", &p));
        OK(qw_cell(w, "tank.volume", volume, qi_point(0), NULL));
        OK(qw_cell(w, "tank.inflow", flow, qi_point(1000000000000), NULL));     /* 0.001 m^3/s */
        OK(qw_cell(w, "tank.tolerance", ratio, qi_point(10000000), NULL));
        OK(qw_cell(w, "tank.gain", per, qi_point(cases[c].value), NULL));
        QkKernel *k = qk_rate_new_gains(slots, 4, moves, 1, gains, 3, guarded);
        CHECK(k != NULL);
        if (k) {
            OK(qw_attach(w, p, k));
            OK(qw_adopt_kernel(w, k, qk_rate_free));
            /* 1000 ticks: a very large gain gives steps of one tick, and the amount is exact for each step length */
            OK(qw_run(w, 1000));
            CHECK_I64(qw_get(w, "tank.volume").lo, 1000);                      /* 0.001 m^3/s for 1 ms, in mm^3 */
            if (cases[c].scale >= -12) CHECK(qw_boundaries(w) >= 1000);
            else CHECK(qw_boundaries(w) < 100);                                /* 10^-24 per second: no limit */
        }
        qw_free(w);
    }
}
