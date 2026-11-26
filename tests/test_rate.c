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

/* qw_new with the watchdog of tests/watch.c: a defect that stalls the run fails at once (quad-tdz) */
static QWorld *watched_new(uint64_t seed, int tick)
{
    QWorld *w = qw_new(seed, tick);
    if (w) CHECK(t_steps(w, 300000));
    return w;
}

/* A tank that leaks: the outflow is volume / empties. The volume is in
 * mm^3 (scale -9), the outflow in the same for each second, and the time
 * constant `empties` in seconds. */
static QWorld *tank(double volume_m3, int64_t empties_s, int64_t tol_e9, QkKernel **kernel)
{
    QWorld *w = watched_new(1, -6);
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
    Rooms r = { watched_new(7, -6), NULL, 0, 0, 0 };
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
    QWorld *w = watched_new(1, -6);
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
    QWorld *w = watched_new(1, -6);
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
    QWorld *w = watched_new(1, -6);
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
    QWorld *w = watched_new(1, -6);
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

/* --- gains (docs/adr/0024, docs/adr/0025) --------------------------------------------------------------- */

#define LOOP(l, r, c, s, m) { QK_GAIN_LOOP, l, r, c, s, QK_NONE, m }
#define RATE(l, s)          { QK_GAIN_RATE, l, QK_NONE, QK_NONE, s, QK_NONE, false }
#define FLOW(t, s)          { QK_GAIN_FLOW, QK_NONE, QK_NONE, QK_NONE, s, t, false }
#define TOL(l, s)           { QK_GAIN_TOL, l, QK_NONE, QK_NONE, s, QK_NONE, false }

/* A tank with a tap and a leak, as in test_rate_balance, and a gain of the
 * leak that the caller gives: 0.01 per second, for a time constant of 100 s.
 * In a world from source the compiler makes the gain from the laws. */
void test_rate_gains(void)
{
    QWorld *w = watched_new(1, -6);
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
    /* one loop of one stock with two gains, the rates of the two flows, and the gains of each flow */
    const QkRateGain gains[] = { LOOP(0, 0, 0, 4, true), LOOP(0, 0, 0, 5, true), RATE(0, 0), RATE(0, 1),
                                 FLOW(0, QK_NONE), FLOW(1, 4), FLOW(1, 5) };
    const bool guarded[] = { true, true };
    QkKernel *k = qk_rate_new_gains(slots, 6, moves, 2, gains, 7, guarded);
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
        /* The sizes of all gains of the loop add, and a gain below zero counts with its size: 0.01 and -0.03
         * per second are a limit of 12.5 s, so 80 steps for each 1000 s. The largest alone gives 60, and the
         * first 20. */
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

/* The entries with no meaning (quad-bie): qk_rate_new_gains gives NULL. */
void test_rate_gain_entries(void)
{
    const QkSlot slots[] = {
        { "inflow", QK_IN, "m^3/s", -15, ANY },    { "outflow", QK_IN, "m^3/s", -15, ANY },
        { "tolerance", QK_IN, "", -9, { 1, 1000000000 } }, { "volume", QK_STOCK, "m^3", -9, ANY },
        { "gain", QK_IN, "s^-1", -12, ANY },       { "other", QK_IN, "s^-1", -12, ANY },
    };
    const QkRateTransfer moves[] = { { "tap", 0, 2, QK_NONE, 3, QK_NONE }, { "leak", 1, 2, 3, QK_NONE, QK_NONE } };
    const bool guarded[] = { true, true }, leak_watched[] = { true, false };
    static const struct { QkRateGain e[5]; uint32_t n; } bad[] = {
        { { LOOP(0, 0, 0, 3, true), FLOW(0, QK_NONE), FLOW(1, 4), RATE(0, 0) }, 4 },          /* a gain that is a stock */
        { { LOOP(0, 0, 0, 0, true), FLOW(0, QK_NONE), FLOW(1, 4), RATE(0, 0) }, 4 },          /* a gain in m^3/s */
        { { LOOP(0, 0, 0, 9, true), FLOW(0, QK_NONE), FLOW(1, 4), RATE(0, 0) }, 4 },          /* a slot that does not exist */
        { { LOOP(0, 0, 0, QK_NONE, true), FLOW(0, QK_NONE), FLOW(1, 4), RATE(0, 0) }, 4 },    /* a gain of a loop with no slot */
        { { LOOP(1, 0, 0, 4, true), FLOW(0, QK_NONE), FLOW(1, 4), RATE(1, 0) }, 4 },          /* the loop 1 with no loop 0 */
        { { LOOP(0, 0, 2, 4, true), LOOP(0, 2, 0, 5, false), FLOW(0, QK_NONE), FLOW(1, 4), RATE(0, 0) }, 5 },   /* no stock 1 */
        { { LOOP(0, 0, 0, 4, true), RATE(1, 0), FLOW(0, QK_NONE), FLOW(1, 4), RATE(0, 0) }, 5 },  /* a rate of a loop with no gain */
        { { LOOP(0, 0, 0, 4, true), RATE(0, 9), FLOW(0, QK_NONE), FLOW(1, 4) }, 4 },  /* a rate slot that does not exist */
        { { LOOP(0, 0, 0, 4, true), FLOW(0, QK_NONE), FLOW(5, 4), RATE(0, 0) }, 4 },          /* a transfer that does not exist */
        { { LOOP(0, 0, 0, 4, true), FLOW(0, QK_NONE), FLOW(1, 4), FLOW(1, QK_NONE), RATE(0, 0) }, 5 },   /* a gain and no gain */
        { { LOOP(0, 0, 0, 4, true), FLOW(0, QK_NONE), RATE(0, 0) }, 3 },                       /* the guarded leak has no entry */
        { { LOOP(0, 0, 0, 4, true), LOOP(0, 0, 0, 4, true), FLOW(0, QK_NONE), FLOW(1, 4), RATE(0, 0) }, 5 },   /* two equal entries */
        { { { 7, QK_NONE, QK_NONE, QK_NONE, 4, QK_NONE, false }, FLOW(0, QK_NONE), FLOW(1, 4) }, 3 },   /* no such kind */
        { { { QK_GAIN_RATE, 0, QK_NONE, QK_NONE, 0, QK_NONE, true }, LOOP(0, 0, 0, 4, true), FLOW(0, QK_NONE), FLOW(1, 4) }, 4 },
        { { { QK_GAIN_LOOP, 0, 0, 0, 4, 1, true }, FLOW(0, QK_NONE), FLOW(1, 4), RATE(0, 0) }, 4 },   /* a gain of a loop with a transfer */
        { { { QK_GAIN_FLOW, 0, QK_NONE, QK_NONE, 4, 1, false }, FLOW(0, QK_NONE) }, 2 },  /* a gain of a flow with a loop */
        { { { QK_GAIN_RATE, 0, 0, QK_NONE, 0, QK_NONE, false }, LOOP(0, 0, 0, 4, true), FLOW(0, QK_NONE), FLOW(1, 4) }, 4 },
        { { LOOP(0, 0, 0, 4, true), FLOW(0, QK_NONE), FLOW(1, 4) }, 3 },          /* a loop with no rate (quad-2pl) */
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        QkKernel *k = qk_rate_new_gains(slots, 6, moves, 2, bad[i].e, bad[i].n, guarded);
        CHECK(k == NULL);
        qk_rate_free(k);
    }
    /* NULL entries with a count, and a guarded transfer with no entries at all */
    CHECK(qk_rate_new_gains(slots, 6, moves, 2, NULL, 2, guarded) == NULL);
    CHECK(qk_rate_new_gains(slots, 6, moves, 2, NULL, 0, guarded) == NULL);
    /* a watched transfer needs no entry, and no guarded transfer needs no entries */
    const QkRateGain tap_only[] = { FLOW(0, QK_NONE) };
    QkKernel *k = qk_rate_new_gains(slots, 6, moves, 2, tap_only, 1, leak_watched);
    CHECK(k != NULL);
    qk_rate_free(k);
    k = qk_rate_new_gains(slots, 6, moves, 2, NULL, 0, NULL);
    CHECK(k != NULL);
    qk_rate_free(k);
    /* a rate can be a stock of the phenomenon, and a stock of two loops has two numbers */
    const QkRateGain two[] = { LOOP(0, 0, 0, 4, true), RATE(0, 3), LOOP(1, 0, 0, 5, false), RATE(1, 0), FLOW(0, QK_NONE), FLOW(1, 4) };
    k = qk_rate_new_gains(slots, 6, moves, 2, two, 6, guarded);
    CHECK(k != NULL);
    qk_rate_free(k);
}

/* A world with one stock that a tap fills at `rate` (in quanta of 10^-15
 * m^3/s), and a gain cell for each of `values` (in quanta of 10^-12 per
 * second). The slots: 0 the rate, 1 the tolerance, 2 the stock, and 3 + i
 * the gain i. The loop of the entries need not be the stock that the tap
 * fills: the kernel does not look at the stocks of a loop. Returns the count
 * of steps for `seconds`, and the volume in *volume. scales: the scale of
 * each gain slot, or NULL for -12 each. */
static uint64_t loop_steps_at(const QkRateGain *entries, uint32_t n, const QInterval *values, const int *scales, uint32_t ngain,
                              QInterval rate, int64_t seconds, int64_t *volume)
{
    QWorld *w = watched_new(1, -6);
    QwKind kv, kf, kr, kp, kg[9];
    QwPhen p;
    OK(qw_kind(w, "volume", "m^3", -9, true, &kv));
    OK(qw_kind(w, "flow", "m^3/s", -15, false, &kf));
    OK(qw_kind(w, "ratio", "", -9, false, &kr));
    OK(qw_kind(w, "per", "s^-1", -12, false, &kp));
    OK(qw_phenomenon(w, "loop", &p));
    OK(qw_cell(w, "loop.a", kv, qi_point(0), NULL));
    OK(qw_cell(w, "loop.rate", kf, rate, NULL));
    OK(qw_cell(w, "loop.tolerance", kr, qi_point(10000000), NULL));
    QkSlot slots[12] = {
        { "rate", QK_IN, "m^3/s", -15, ANY },
        { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "a", QK_STOCK, "m^3", -9, ANY },
    };
    static const char *const names[] = { "g0", "g1", "g2", "g3", "g4", "g5", "g6", "g7", "g8" };
    for (uint32_t i = 0; i < ngain; i++) {
        char path[32], kind[32];
        snprintf(path, sizeof path, "loop.%s", names[i]);
        snprintf(kind, sizeof kind, "per%u", i);
        kg[i] = kp;
        if (scales) OK(qw_kind(w, kind, "s^-1", (int8_t) scales[i], false, &kg[i]));
        OK(qw_cell(w, path, kg[i], values[i], NULL));
        slots[3 + i] = (QkSlot) { names[i], QK_IN, "s^-1", (int8_t) (scales ? scales[i] : -12), ANY };
    }
    const QkRateTransfer tap = { "tap", 0, 1, QK_NONE, 2, QK_NONE };
    const bool guarded[] = { true };
    QkKernel *k = qk_rate_new_gains(slots, 3 + ngain, &tap, 1, entries, n, guarded);
    CHECK(k != NULL);
    uint64_t steps = 0;
    if (k) {
        OK(qw_attach(w, p, k));
        OK(qw_adopt_kernel(w, k, qk_rate_free));
        OK(qw_run(w, TICKS(seconds)));
        steps = qw_boundaries(w);
        *volume = qw_get(w, "loop.a").lo;
    }
    qw_free(w);
    return steps;
}

static uint64_t loop_steps(const QkRateGain *entries, uint32_t n, const QInterval *values, uint32_t ngain, int64_t rate,
                           int64_t seconds, int64_t *volume)
{
    return loop_steps_at(entries, n, values, NULL, ngain, qi_point(rate), seconds, volume);
}

#define PER(x) qi_point((int64_t) ((x) * 1e12))

/* The limit of a loop of 1, 2 and 3 stocks (ADR 0025). A tap with a constant
 * rate needs no step of its own, so the steps are the limit of the loop: a
 * doubling from one tick up to the limit, about 26 steps for 50 s, and then
 * steps of the limit. */
void test_rate_loops(void)
{
    int64_t v = 0;
    const int64_t litre = 1000000000000;                                    /* 0.001 m^3/s */
    /* one stock with the gain 0.01 per second: a limit of 50 s, 20 steps for 1000 s */
    {
        const QkRateGain e[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, QK_NONE) };
        const QInterval g[] = { PER(0.01) };
        uint64_t steps = loop_steps(e, 3, g, 1, litre, 1000, &v);
        CHECK(steps >= 40 && steps <= 50);
        CHECK_I64(v, 1000000000);
        /* a range: its size is the larger end, 0.05 per second, so the limit is 10 s */
        const QInterval r[] = { { 10000000000, 50000000000 } };
        steps = loop_steps(e, 3, r, 1, litre, 1000, &v);
        CHECK(steps >= 115 && steps <= 130);
        const QInterval below[] = { { -50000000000, -10000000000 } };
        steps = loop_steps(e, 3, below, 1, litre, 1000, &v);
        CHECK(steps >= 115 && steps <= 130);
        CHECK_I64(v, 1000000000);
    }
    /* Two stocks that follow each other, with no gain of a stock for itself: 0.04 and 0.01 per second. The
     * eigenvalues are ±0.02 per second, and the limit is 25 s: 40 steps for 1000 s. The largest row sum gives
     * 0.04 per second, a limit of 12.5 s and 80 steps. The matrix has period 2, and the power iteration
     * still finds the eigenvalue. */
    {
        const QkRateGain e[] = { LOOP(0, 0, 1, 3, false), LOOP(0, 1, 0, 4, false), RATE(0, 0), FLOW(0, QK_NONE) };
        const QInterval g[] = { PER(0.04), PER(0.01) };
        uint64_t steps = loop_steps(e, 4, g, 2, litre, 1000, &v);
        CHECK(steps >= 60 && steps <= 70);
        CHECK_I64(v, 1000000000);
    }
    /* A damped swing of two stocks: x' = -0.05 x - 0.3 y, y' = 0.3 x - 0.05 y. The sizes give 0.35 per second
     * and a limit of 1.43 s. An explicit step grows the swing above |T| / D = 0.1 / 0.0925 = 1.08 s, so the
     * limit is half of that, 0.54 s: 1850 steps for 1000 s. The signs come from `minus`: a flow that takes
     * from its stock. */
    {
        const QkRateGain e[] = { LOOP(0, 0, 0, 3, true), LOOP(0, 0, 1, 4, true), LOOP(0, 1, 0, 5, false), LOOP(0, 1, 1, 6, true),
                                 RATE(0, 0), FLOW(0, QK_NONE) };
        const QInterval g[] = { PER(0.05), PER(0.3), PER(0.3), PER(0.05) };
        uint64_t steps = loop_steps(e, 6, g, 4, litre, 1000, &v);
        CHECK(steps >= 1850 && steps <= 1880);
        CHECK_I64(v, 1000000000);
        /* with gains that do not swing (the same sizes, and each gain takes from its row): no rule of the swing */
        const QkRateGain plain[] = { LOOP(0, 0, 0, 3, true), LOOP(0, 0, 1, 4, false), LOOP(0, 1, 0, 5, false), LOOP(0, 1, 1, 6, true),
                                     RATE(0, 0), FLOW(0, QK_NONE) };
        steps = loop_steps(plain, 6, g, 4, litre, 1000, &v);
        CHECK(steps >= 700 && steps <= 730);                                  /* 1.43 s */
    }
    /* Three stocks in a ring, as three pipes of 0.1 per second between three tanks. The gains have the sizes
     * 1, 10 and 100 of the stocks in them: a gain on i for j is 0.1 × S_j / S_i. The eigenvalue of the sizes
     * does not depend on the sizes: 0.4 per second, a limit of 1.25 s and 800 steps. The largest row sum is
     * 11.2 per second, 0.045 s and 22000 steps. */
    {
        const double s[3] = { 1, 10, 100 };
        QkRateGain e[11];
        QInterval g[9];
        uint32_t n = 0;
        for (uint32_t i = 0; i < 3; i++)
            for (uint32_t j = 0; j < 3; j++) {
                g[n] = PER((i == j ? 0.2 : 0.1) * s[j] / s[i]);
                e[n] = (QkRateGain) LOOP(0, i, j, 3 + n, i == j);
                n++;
            }
        e[9] = (QkRateGain) RATE(0, 0);
        e[10] = (QkRateGain) FLOW(0, QK_NONE);
        uint64_t steps = loop_steps(e, 11, g, 9, litre, 1000, &v);
        CHECK(steps >= 800 && steps <= 830);
        CHECK_I64(v, 1000000000);
        /* at rest: the rate is zero, and the loop gives no limit */
        steps = loop_steps(e, 11, g, 9, 0, 1000, &v);
        CHECK(steps < 40);
        CHECK_I64(v, 0);
        /* A gain with no bound counts as zero, and the other gains still limit the step (quad-b26). Without the
         * gain on 1 for 1 the eigenvalue is 0.356 per second, a limit of 1.40 s and 713 steps. The run is
         * right. */
        g[4] = qi_top();
        steps = loop_steps(e, 11, g, 9, litre, 1000, &v);
        CHECK(steps >= 713 && steps <= 740);
        CHECK_I64(v, 1000000000);
    }
}

/* The scales of the gains of a loop with the sizes of its stocks in them
 * (quad-b26). A gain on i for j has the scale -12 + e_j - e_i, and its value
 * is the gain times 10^(e_j - e_i). The kernel balances the gains by their
 * values (quad-sab), so each loop gives the same steps as with the sizes 1.
 * Without that, the large gain of a pair stops at 4 per tick and its partner
 * rounds up to one unit, so the bound is too large where the pair decides
 * it. */
void test_rate_loop_scales(void)
{
    int64_t v = 0;
    const int64_t litre = 1000000000000;
    /* A tank a of 10^12 m^3 and a tank b of 1 m^3: sizes 10^13 and 10. A pipe of 10^-4 per second between
     * them and a drain of 100 per second on b. The gains are all 10^8 units of their scales, and the drain
     * 10^14. The eigenvalue is 100.0002 per second: a limit of 5 ms, about 200 steps for 1 s. */
    {
        const QkRateGain e[] = { LOOP(0, 0, 0, 3, true), LOOP(0, 0, 1, 4, true), LOOP(0, 1, 0, 5, false), LOOP(0, 1, 1, 6, false),
                                 LOOP(0, 1, 1, 7, true), RATE(0, 0), FLOW(0, QK_NONE) };
        const QInterval g[] = { qi_point(100000000), qi_point(100000000), qi_point(100000000), qi_point(100000000),
                                qi_point(100000000000000) };
        const int scales[] = { -12, -24, 0, -12, -12 };
        uint64_t steps = loop_steps_at(e, 7, g, scales, 5, qi_point(litre), 1, &v);
        CHECK(steps >= 200 && steps <= 230);
        CHECK_I64(v, 1000000);
    }
    /* A pair with no gain on its own stock, as in test_rate_loops: 0.04 and 0.01 per second, with the ratio
     * 10^9 of the sizes. The scale c is the mean of the scales, -12. */
    {
        const QkRateGain e[] = { LOOP(0, 0, 1, 3, false), LOOP(0, 1, 0, 4, false), RATE(0, 0), FLOW(0, QK_NONE) };
        const QInterval g[] = { qi_point(40000000000), qi_point(10000000000) };
        const int scales[] = { -3, -21 };
        uint64_t steps = loop_steps_at(e, 4, g, scales, 2, qi_point(litre), 1000, &v);
        CHECK(steps >= 60 && steps <= 70);
        CHECK_I64(v, 1000000000);
    }
    /* The damped swing of test_rate_loops with the ratio 10^12 of the sizes. The trace and the determinant do
     * not change, so the rule of the swing gives 0.54 s and 1850 steps. */
    {
        const QkRateGain e[] = { LOOP(0, 0, 0, 3, true), LOOP(0, 0, 1, 4, true), LOOP(0, 1, 0, 5, false), LOOP(0, 1, 1, 6, true),
                                 RATE(0, 0), FLOW(0, QK_NONE) };
        const QInterval g[] = { PER(0.05), qi_point(300000000000), qi_point(300000000000), PER(0.05) };
        const int scales[] = { -12, 0, -24, -12 };
        uint64_t steps = loop_steps_at(e, 6, g, scales, 4, qi_point(litre), 1000, &v);
        CHECK(steps >= 1850 && steps <= 1880);
        CHECK_I64(v, 1000000000);
    }
}

/* Scales of the gains that do not have the form c + e_j - e_i (quad-sab).
 * The kernel balances the gains by their values, so the scales do not
 * matter. A balance from the scales put one gain above 4 per tick, where it
 * was cut, and its partner below one unit: a bound too small by 60 to 500
 * times, and 34 steps where about 2000 are right. */
void test_rate_loop_balance(void)
{
    int64_t v = 0;
    const int64_t litre = 1000000000000;
    /* x' = -0.001 x - y and y' = -x - 0.001 y: the eigenvalues are about 1 and -1, and the bound of the sizes is
     * 1.001 per second. The gains on 0 for 1 and on 1 for 0 have the scale 0, the gains on a stock for itself the
     * scale -12. The limit is about 0.5 s: 2000 steps for 1000 s */
    {
        const QkRateGain e[] = { LOOP(0, 0, 0, 3, true), LOOP(0, 0, 1, 4, true), LOOP(0, 1, 0, 5, true), LOOP(0, 1, 1, 6, true),
                                 RATE(0, 0), FLOW(0, QK_NONE) };
        const QInterval g[] = { qi_point(1000000000), qi_point(1), qi_point(1), qi_point(1000000000) };
        const int scales[] = { -12, 0, 0, -12 };
        uint64_t steps = loop_steps_at(e, 6, g, scales, 4, qi_point(litre), 1000, &v);
        CHECK(steps >= 1900 && steps <= 2200);
        CHECK_I64(v, 1000000000);
    }
    /* A pair with no gain on its own stock, with the scales 3 and -27 and the values 10^12 and 10^-12 per second: a
     * swing with no damping, x' = -y and y' = x. The floor of the second limit holds also for T = 0 (quad-tkx):
     * 0.01 / root(D) = 0.01 s with D = 1 after the balance, so about 1000 steps for 10 s. Without the balance D is
     * wrong by many powers of ten. */
    {
        const QkRateGain e[] = { LOOP(0, 0, 1, 3, true), LOOP(0, 1, 0, 4, false), RATE(0, 0), FLOW(0, QK_NONE) };
        const QInterval g[] = { qi_point(1000000000), qi_point(1000000000000000) };
        const int scales[] = { 3, -27 };
        uint64_t steps = loop_steps_at(e, 4, g, scales, 2, qi_point(litre), 10, &v);
        CHECK(steps >= 1000 && steps <= 1030);
    }
    /* A damped swing with a gain of 9 × 10^6 per second and its partner of 1.1 × 10^-7 per second. Balanced, the
     * two cross gains are about 1 per second each: the eigenvalues are -0.1 ± 0.995i, and the rule of the swing
     * gives 0.1 s. A gain that is cut at 4 per tick makes D 2.25 times too small, and the swing grows. */
    {
        const QkRateGain e[] = { LOOP(0, 0, 0, 3, true), LOOP(0, 0, 1, 4, true), LOOP(0, 1, 0, 5, false), LOOP(0, 1, 1, 6, true),
                                 RATE(0, 0), FLOW(0, QK_NONE) };
        const QInterval g[] = { qi_point(1), qi_point(11), qi_point(9000000), qi_point(1) };
        const int scales[] = { -1, -8, 0, -1 };
        uint64_t steps = loop_steps_at(e, 6, g, scales, 4, qi_point(litre), 100, &v);
        CHECK(steps >= 1000 && steps <= 1030);                             /* 100 s in steps of 0.1 s */
    }
    /* A loop of four stocks whose gains are 10^5 to 10^36 times apart. One round of the balance leaves gains 10^55
     * apart, more than the unit of the sums holds: the step is then one tick. More rounds give gains within 10^3
     * of each other, and the bound is a few per second. */
    {
        const QkRateGain e[] = { LOOP(0, 1, 0, 3, false), LOOP(0, 2, 1, 4, false), LOOP(0, 1, 2, 5, false), LOOP(0, 3, 2, 6, false),
                                 LOOP(0, 2, 0, 7, false), LOOP(0, 0, 3, 8, false), LOOP(0, 3, 0, 9, false), RATE(0, 0),
                                 FLOW(0, QK_NONE) };
        const QInterval g[] = { qi_point(1), qi_point(1), qi_point(1), qi_point(1), qi_point(1), qi_point(1), qi_point(1) };
        const int scales[] = { 5, -28, 30, 36, -24, -13, 13 };
        uint64_t steps = loop_steps_at(e, 9, g, scales, 7, qi_point(litre), 10, &v);
        CHECK(steps >= 150 && steps <= 300);                               /* about 216; 10^7 with one round */
    }
}

/* Rules of the limit of a loop that a third hunt changed and that no test
 * saw (R6, R11, R24, R30). */
void test_rate_loop_rounding(void)
{
    int64_t v = 0;
    const int64_t litre = 1000000000000;
    /* R6. A pair with the gains of 1 and 2 units of 10^-18 per tick: the eigenvalue is the root of 2. Each
     * quotient of the iteration rounds up, so the bound is 2 units and the limit 2.5 × 10^11 s. A quotient
     * that rounds down gives 1 unit, below the eigenvalue: a limit of 5 × 10^11 s, longer than half of the
     * time constant. For 9 × 10^12 s that is 94 steps (58 that double the step, and 36 of the limit), and
     * 77 steps with a quotient that rounds down. */
    {
        const QkRateGain e[] = { LOOP(0, 0, 1, 3, false), LOOP(0, 1, 0, 4, false), RATE(0, 0), FLOW(0, QK_NONE) };
        const QInterval g[] = { qi_point(1), qi_point(2) };
        uint64_t steps = loop_steps(e, 4, g, 2, litre, 9000000000000, &v);
        CHECK(steps >= 90 && steps <= 98);
    }
    /* R11. One stock with nine gains of 0.999 units each, in a slot of scale -15. The size of each gain
     * rounds up to one unit: a bound of 9 units and a limit of 5.6 × 10^10 s, 218 steps for 9 × 10^12 s. A
     * size that rounds down is zero, and the loop gives no limit: 64 steps. */
    {
        QkRateGain e[11];
        QInterval g[9];
        int scales[9];
        for (uint32_t i = 0; i < 9; i++) {
            e[i] = (QkRateGain) LOOP(0, 0, 0, 3 + i, true);
            g[i] = qi_point(999);
            scales[i] = -15;
        }
        e[9] = (QkRateGain) RATE(0, 0);
        e[10] = (QkRateGain) FLOW(0, QK_NONE);
        uint64_t steps = loop_steps_at(e, 11, g, scales, 9, qi_point(litre), 9000000000000, &v);
        CHECK(steps >= 210 && steps <= 225);
    }
    /* R24. The loop moves while the middle of a rate is not zero. A rate of 0 to 2 litres per second has the
     * middle 1 litre per second, so the gain 0.01 per second limits the step to 50 s: 40 to 50 steps for
     * 1000 s. The lower end of the range is zero, and it says nothing. */
    {
        const QkRateGain e[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, QK_NONE) };
        const QInterval g[] = { PER(0.01) };
        uint64_t steps = loop_steps_at(e, 3, g, NULL, 1, (QInterval) { 0, 2 * litre }, 1000, &v);
        CHECK(steps >= 40 && steps <= 50);
        CHECK_I64(v, 1000000000);                                          /* the tap moves at the middle */
        /* a range of -1 to 1 quantum has the middle zero: the loop is at rest */
        steps = loop_steps_at(e, 3, g, NULL, 1, (QInterval) { -1, 1 }, 1000, &v);
        CHECK(steps < 40);
    }
    /* R30. One stock with a gain in a slot of scale 8 and a value of 9 × 10^18: in units of 10^-18 per tick
     * that is 9 × 10^38, more than the arithmetic holds. The size stops at 4 per tick, and the step is one
     * tick. Without the guard the product overflows. That is undefined behaviour: the sanitizer of `make
     * asan` stops the test, and an optimized build can give any size. */
    {
        const QkSlot slots[] = {
            { "inflow", QK_IN, "m^3/s", -15, ANY },
            { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
            { "volume", QK_STOCK, "m^3", -9, ANY },
            { "gain", QK_IN, "s^-1", 8, ANY },
        };
        const QkRateTransfer moves[] = { { "tap", 0, 1, QK_NONE, 2, QK_NONE } };
        const QkRateGain gains[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, QK_NONE) };
        const bool guarded[] = { true };
        QWorld *w = watched_new(1, -6);
        QwKind volume, flow, ratio, per;
        QwPhen p;
        OK(qw_kind(w, "volume", "m^3", -9, true, &volume));
        OK(qw_kind(w, "flow", "m^3/s", -15, false, &flow));
        OK(qw_kind(w, "ratio", "", -9, false, &ratio));
        OK(qw_kind(w, "per", "s^-1", 8, false, &per));
        OK(qw_phenomenon(w, "tank", &p));
        OK(qw_cell(w, "tank.volume", volume, qi_point(0), NULL));
        OK(qw_cell(w, "tank.inflow", flow, qi_point(litre), NULL));
        OK(qw_cell(w, "tank.tolerance", ratio, qi_point(10000000), NULL));
        OK(qw_cell(w, "tank.gain", per, qi_point(9000000000000000000), NULL));
        QkKernel *k = qk_rate_new_gains(slots, 4, moves, 1, gains, 3, guarded);
        CHECK(k != NULL);
        if (k) {
            OK(qw_attach(w, p, k));
            OK(qw_adopt_kernel(w, k, qk_rate_free));
            OK(qw_run(w, 1000));
            CHECK(qw_boundaries(w) >= 1000);
            CHECK_I64(qw_get(w, "tank.volume").lo, 1000);
        }
        qw_free(w);
    }
}

/* The second limit of a swing of two stocks (quad-k77, quad-tkx). With no
 * damping, x' = -y and y' = x: no explicit step is stable, and the second
 * limit is the floor tolerance / root(D), 0.01 s for the tolerance of 1 %
 * of the tap: about 100 steps for 1 s, and 14 that double the step from one
 * tick. The first limit, 1 / (2 × 1) s, is longer. */
void test_rate_swing_floor(void)
{
    int64_t v = 0;
    const int64_t litre = 1000000000000;
    const QkRateGain e[] = { LOOP(0, 0, 0, 3, true), LOOP(0, 0, 1, 4, true), LOOP(0, 1, 0, 5, false), LOOP(0, 1, 1, 6, true),
                             RATE(0, 0), FLOW(0, QK_NONE) };
    const QInterval g[] = { PER(0), PER(1), PER(1), PER(0) };
    uint64_t steps = loop_steps(e, 6, g, 4, litre, 1, &v);
    CHECK(steps >= 100 && steps <= 120);
    CHECK_I64(v, 1000000);
    /* A damped swing with little damping: x' = -e x - y and y' = x - e y with e = 10^-5 per second. The damping
     * ratio 10^-5 is below the tolerance, and the second limit is |T| / (2 D) = 10^-5 s with no floor. That is
     * 9.99999 ticks, and the step rounds down to 9 ticks: 111111 steps for 1 s. A floor of 0.01 s made such a
     * swing grow. */
    const QInterval little[] = { PER(0.00001), PER(1), PER(1), PER(0.00001) };
    steps = loop_steps(e, 6, little, 4, litre, 1, &v);
    CHECK(steps >= 110000 && steps <= 112000);
    /* with the damping ratio 0.1: |T| / (2 D) = 0.099 s */
    const QInterval damped[] = { PER(0.1), PER(1), PER(1), PER(0.1) };
    steps = loop_steps(e, 6, damped, 4, litre, 10, &v);
    CHECK(steps >= 101 && steps <= 125);                                   /* 101 steps of 0.099 s, and the doubling */
}

/* The floor of the second limit takes the smallest tolerance of the flows
 * of the loop (quad-x50). The tap of the owner has a tolerance of 1 %, and a
 * flow of another kernel on the loop has 0.1 %, in a slot of the scale -6.
 * The swing with no damping of test_rate_swing_floor then has the floor
 * 0.001 s: about 1000 steps for 1 s, and not 100. */
void test_rate_swing_floor_of_the_loop(void)
{
    static const QkSlot slots[] = {
        { "rate", QK_IN, "m^3/s", -15, ANY }, { "tolerance", QK_IN, "", -9, { 1, 1000000000 } }, { "a", QK_STOCK, "m^3", -9, ANY },
        { "g0", QK_IN, "s^-1", -12, ANY },    { "g1", QK_IN, "s^-1", -12, ANY },                  { "g2", QK_IN, "s^-1", -12, ANY },
        { "g3", QK_IN, "s^-1", -12, ANY },    { "other", QK_IN, "", -6, ANY },
    };
    const QkRateTransfer tap = { "tap", 0, 1, QK_NONE, 2, QK_NONE };
    const bool guarded[] = { true };
    for (int with = 0; with < 2; with++) {
        QkRateGain e[8] = { LOOP(0, 0, 0, 3, true), LOOP(0, 0, 1, 4, true), LOOP(0, 1, 0, 5, false), LOOP(0, 1, 1, 6, true),
                            RATE(0, 0), FLOW(0, QK_NONE), TOL(0, 1), TOL(0, 7) };
        QWorld *w = watched_new(1, -6);
        QwKind kv, kf, kr, kp, ko;
        QwPhen p;
        OK(qw_kind(w, "volume", "m^3", -9, true, &kv));
        OK(qw_kind(w, "flow", "m^3/s", -15, false, &kf));
        OK(qw_kind(w, "ratio", "", -9, false, &kr));
        OK(qw_kind(w, "per", "s^-1", -12, false, &kp));
        OK(qw_kind(w, "part", "", -6, false, &ko));
        OK(qw_phenomenon(w, "loop", &p));
        OK(qw_cell(w, "loop.a", kv, qi_point(0), NULL));
        OK(qw_cell(w, "loop.rate", kf, qi_point(1000000000000), NULL));
        OK(qw_cell(w, "loop.tolerance", kr, qi_point(10000000), NULL));          /* 1 % */
        OK(qw_cell(w, "loop.g0", kp, PER(0), NULL));
        OK(qw_cell(w, "loop.g1", kp, PER(1), NULL));
        OK(qw_cell(w, "loop.g2", kp, PER(1), NULL));
        OK(qw_cell(w, "loop.g3", kp, PER(0), NULL));
        OK(qw_cell(w, "loop.other", ko, qi_point(1000), NULL));                 /* 0.1 % in units of 10^-6 */
        QkKernel *k = qk_rate_new_gains(slots, 8, &tap, 1, e, with ? 8 : 6, guarded);
        CHECK(k != NULL);
        if (k) {
            OK(qw_attach(w, p, k));
            OK(qw_adopt_kernel(w, k, qk_rate_free));
            OK(qw_run(w, TICKS(1)));
            const uint64_t steps = qw_boundaries(w);
            if (with) CHECK(steps >= 1000 && steps <= 1030);
            else CHECK(steps >= 100 && steps <= 120);                           /* the tolerance of the owner only */
        }
        qw_free(w);
    }
    /* the constructor checks the new kind */
    static const struct { QkRateGain e[5]; uint32_t n; } bad[] = {
        { { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, QK_NONE), TOL(1, 1) }, 4 },                   /* a loop with no gain */
        { { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, QK_NONE), TOL(0, 2) }, 4 },                   /* a stock */
        { { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, QK_NONE), TOL(0, 9) }, 4 },                   /* no such slot */
        { { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, QK_NONE), { QK_GAIN_TOL, 0, 0, QK_NONE, 1, QK_NONE, false } }, 4 },
        { { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, QK_NONE), { QK_GAIN_TOL, 0, QK_NONE, QK_NONE, 1, 0, false } }, 4 },
        { { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, QK_NONE), { QK_GAIN_TOL, 0, QK_NONE, QK_NONE, 1, QK_NONE, true } }, 4 },
        { { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, QK_NONE), { QK_GAIN_TOL, QK_NONE, QK_NONE, QK_NONE, 1, QK_NONE, false } }, 4 },
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        QkKernel *k = qk_rate_new_gains(slots, 8, &tap, 1, bad[i].e, bad[i].n, guarded);
        CHECK(k == NULL);
        qk_rate_free(k);
    }
}

/* A swing with a trace of zero or above (quad-tkx). The rule |T| / (2 D)
 * is for a damped swing only, so a swing with T >= 0 had no second limit:
 * x' = -y, y' = x grew to a size of 55 in 100 s. The floor tolerance /
 * root(D) holds for each swing: 0.01 s, about 1000 steps for 10 s. The same
 * with a small growth, T = 2 × 10^-5. A loop that does not swing (D < 0)
 * has no second limit. */
void test_rate_swing_with_no_damping(void)
{
    int64_t v = 0;
    const int64_t litre = 1000000000000;
    const QkRateGain pure[] = { LOOP(0, 0, 1, 3, true), LOOP(0, 1, 0, 4, false), RATE(0, 0), FLOW(0, QK_NONE) };
    const QInterval g[] = { PER(1), PER(1) };
    uint64_t steps = loop_steps(pure, 4, g, 2, litre, 10, &v);
    CHECK(steps >= 1000 && steps <= 1030);
    const QkRateGain grow[] = { LOOP(0, 0, 0, 3, false), LOOP(0, 0, 1, 4, true), LOOP(0, 1, 0, 5, false), LOOP(0, 1, 1, 6, false),
                                RATE(0, 0), FLOW(0, QK_NONE) };
    const QInterval gg[] = { PER(0.00001), PER(1), PER(1), PER(0.00001) };
    steps = loop_steps(grow, 6, gg, 4, litre, 10, &v);
    CHECK(steps >= 1000 && steps <= 1030);
    /* x' = y, y' = x: real eigenvalues 1 and -1, no swing, and the first limit of 0.5 s */
    const QkRateGain saddle[] = { LOOP(0, 0, 1, 3, false), LOOP(0, 1, 0, 4, false), RATE(0, 0), FLOW(0, QK_NONE) };
    steps = loop_steps(saddle, 4, g, 2, litre, 10, &v);
    CHECK(steps >= 20 && steps <= 45);
}

/* A world with a swing of two stocks and a tolerance entry of the loop:
 * gains of `a`, `b01`, `b10` and `a` in units of 10^-12 per second (j00 =
 * -a, j01 = -b01, j10 = b10, j11 = -a), and the tolerance `tol` in units of
 * 10^-9. Returns the count of steps for `ticks`. */
static uint64_t floor_steps(int64_t a, int64_t b01, int64_t b10, int64_t tol, int64_t ticks)
{
    static const QkSlot slots[] = {
        { "rate", QK_IN, "m^3/s", -15, ANY }, { "tolerance", QK_IN, "", -9, { 1, 1000000000 } }, { "a", QK_STOCK, "m^3", -9, ANY },
        { "g0", QK_IN, "s^-1", -12, ANY },    { "g1", QK_IN, "s^-1", -12, ANY },                  { "g2", QK_IN, "s^-1", -12, ANY },
        { "g3", QK_IN, "s^-1", -12, ANY },    { "tl", QK_IN, "", -9, ANY },
    };
    const QkRateTransfer tap = { "tap", 0, 1, QK_NONE, 2, QK_NONE };
    const bool guarded[] = { true };
    const QkRateGain e[] = { LOOP(0, 0, 0, 3, true), LOOP(0, 0, 1, 4, true), LOOP(0, 1, 0, 5, false), LOOP(0, 1, 1, 6, true),
                             RATE(0, 0), FLOW(0, QK_NONE), TOL(0, 7) };
    QWorld *w = watched_new(1, -6);
    QwKind kv, kf, kr, kp;
    QwPhen p;
    OK(qw_kind(w, "volume", "m^3", -9, true, &kv));
    OK(qw_kind(w, "flow", "m^3/s", -15, false, &kf));
    OK(qw_kind(w, "ratio", "", -9, false, &kr));
    OK(qw_kind(w, "per", "s^-1", -12, false, &kp));
    OK(qw_phenomenon(w, "loop", &p));
    OK(qw_cell(w, "loop.a", kv, qi_point(0), NULL));
    OK(qw_cell(w, "loop.rate", kf, qi_point(1000000000000), NULL));
    OK(qw_cell(w, "loop.tolerance", kr, qi_point(10000000), NULL));
    OK(qw_cell(w, "loop.g0", kp, qi_point(a), NULL));
    OK(qw_cell(w, "loop.g1", kp, qi_point(b01), NULL));
    OK(qw_cell(w, "loop.g2", kp, qi_point(b10), NULL));
    OK(qw_cell(w, "loop.g3", kp, qi_point(a), NULL));
    OK(qw_cell(w, "loop.tl", kr, qi_point(tol), NULL));
    QkKernel *k = qk_rate_new_gains(slots, 8, &tap, 1, e, 7, guarded);
    CHECK(k != NULL);
    uint64_t steps = 0;
    if (k) {
        OK(qw_attach(w, p, k));
        OK(qw_adopt_kernel(w, k, qk_rate_free));
        OK(qw_run(w, ticks));
        steps = qw_boundaries(w);
    }
    qw_free(w);
    return steps;
}

/* Two rules of the floor of the second limit that a fourth hunt changed and
 * that no test saw (M8, M22). */
void test_rate_swing_floor_rounding(void)
{
    /* M8. A swing with no damping and the cross gains of 1 and 2 units of 10^-18 per tick: D is 2 units, and its
     * root rounds up to 2. The floor is 0.01 × 10^9 / 2 = 5 × 10^15 ticks: 1800 steps for 9 × 10^18 ticks, and
     * about 53 that double the step. A root that rounds down is 1: a floor of 10^16 ticks, longer than the exact
     * value. */
    {
        uint64_t steps = floor_steps(0, 1, 2, 10000000, 9000000000000000000);
        CHECK(steps >= 1800 && steps <= 1900);                              /* 954 with a root that rounds down */
    }
    /* M22. The least tolerance is one unit of 10^-9, and no more. A swing with no damping and ω = 10^-3 per
     * second: the floor 10^-9 / 10^-3 s is one tick. A least tolerance of 1000 units gives a floor of 1000 ticks. */
    {
        uint64_t steps = floor_steps(0, 1000000000, 1000000000, 1, 10000);
        CHECK(steps >= 9900 && steps <= 10010);                             /* 20 with a least tolerance of 1000 */
    }
}

/* R26 of a third hunt. A watched rate that turned once holds its step at
 * the time since its last change, also while its next changes are not
 * turns (ADR 0020 section 5). The tap goes up at 10 s, down at 20 s (a
 * turn), and a little down again at 30 s. At 30 s the change is 0.1 % of the
 * rate, so the rule of the tolerance allows two times the span of 10 s. The
 * turn holds the step at 10 s: two steps from 30 s to 50 s. With no hold
 * there is one step of 20 s. */
void test_rate_turn_holds_the_step(void)
{
    QWorld *w = watched_new(1, -6);
    QwKind volume, flow, ratio;
    QwPhen p;
    OK(qw_kind(w, "volume", "m^3", -9, true, &volume));
    OK(qw_kind(w, "flow", "m^3/s", -15, false, &flow));
    OK(qw_kind(w, "ratio", "", -9, false, &ratio));
    OK(qw_phenomenon(w, "tank", &p));
    OK(qw_cell(w, "tank.volume", volume, qi_point(0), NULL));
    OK(qw_cell(w, "tank.inflow", flow, qi_point(1000000000000), NULL));        /* 0.001 m^3/s */
    OK(qw_cell(w, "tank.tolerance", ratio, qi_point(10000000), NULL));
    const QkSlot slots[] = {
        { "inflow", QK_IN, "m^3/s", -15, ANY },
        { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "volume", QK_STOCK, "m^3", -9, ANY },
    };
    const QkRateTransfer tap = { "tap", 0, 1, QK_NONE, 2, QK_NONE };
    QkKernel *k = qk_rate_new(slots, 3, &tap, 1);
    CHECK(k != NULL);
    if (k) {
        OK(qw_attach(w, p, k));
        OK(qw_adopt_kernel(w, k, qk_rate_free));
        OK(qw_run(w, TICKS(10)));
        OK(qw_input(w, "tank.inflow", qi_point(1010000000000)));             /* up by 1 % */
        OK(qw_run(w, TICKS(20)));
        OK(qw_input(w, "tank.inflow", qi_point(1000000000000)));             /* down: a turn */
        OK(qw_run(w, TICKS(30)));
        OK(qw_input(w, "tank.inflow", qi_point(999000000000)));              /* down by 0.1 %: no turn */
        const uint64_t before = qw_boundaries(w);
        OK(qw_run(w, TICKS(50)));
        CHECK_I64((int64_t) (qw_boundaries(w) - before), 2);
    }
    qw_free(w);
}

/* A tank at a balance: a tap of 0.002 m^3/s and a leak of volume / 100 s,
 * with the entries and the guards of the caller, and a gain cell "gain" in
 * slot 4 with the value `gain`. Near a balance the rule of the tolerance
 * alone gives steps that are too long, and the stock swings (see
 * test_rate_balance). So the kernel needs the gains or the watch. */
static QWorld *balance(const QkRateGain *entries, uint32_t n, const bool *guarded, QInterval gain)
{
    QWorld *w = watched_new(1, -6);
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
    OK(qw_cell(w, "tank.inflow", flow, qi_point(2000000000000), NULL));       /* 0.002 m^3/s */
    OK(qw_derived_cell(w, "tank.outflow", flow, qi_top(), &f));
    OK(qw_cell(w, "tank.tolerance", ratio, qi_point(10000000), NULL));
    OK(qw_cell(w, "tank.gain", per, gain, NULL));
    CHECK(qn_quotient(qw_net(w), f, v, e, NULL) == QN_OK);
    const QkSlot slots[] = {
        { "inflow", QK_IN, "m^3/s", -15, ANY },
        { "outflow", QK_IN, "m^3/s", -15, ANY },
        { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "volume", QK_STOCK, "m^3", -9, ANY },
        { "gain", QK_IN, "s^-1", -12, ANY },
    };
    const QkRateTransfer moves[] = { { "tap", 0, 2, QK_NONE, 3, QK_NONE }, { "leak", 1, 2, 3, QK_NONE, QK_NONE } };
    QkKernel *k = qk_rate_new_gains(slots, 5, moves, 2, entries, n, guarded);
    CHECK(k != NULL);
    if (k) {
        OK(qw_attach(w, p, k));
        OK(qw_adopt_kernel(w, k, qk_rate_free));
    }
    return w;
}

/* The volume of the balance world stays at the balance of 0.2 m^3 */
static void stays_at_balance(QWorld *w)
{
    OK(qw_run(w, TICKS(2000)));                                        /* 20 time constants */
    CHECK(llabs(qw_get(w, "tank.volume").lo - 200000000) <= 200000);   /* within 0.1 % */
    OK(qw_run(w, TICKS(100000)));
    CHECK(llabs(qw_get(w, "tank.volume").lo - 200000000) <= 20);
}

/* A flow has one guard at least (ADR 0025 section 4): the gains, or the
 * watch for turns. */
void test_rate_watch(void)
{
    const bool guarded[] = { true, true }, leak_watched[] = { true, false };
    /* The leak is watched, and the kernel owns a loop with a small gain that is not of the leak. The gains of
     * that loop do not guard the leak, so the kernel watches it. */
    {
        const QkRateGain e[] = { LOOP(0, 0, 0, 4, false), RATE(0, 0), FLOW(0, QK_NONE) };
        QWorld *w = balance(e, 3, leak_watched, qi_point(1));
        stays_at_balance(w);
        qw_free(w);
    }
    /* The leak is guarded by its own gain, and the gain has no bound: the loop gives no limit, so the kernel
     * watches the leak. */
    {
        const QkRateGain e[] = { LOOP(0, 0, 0, 4, true), RATE(0, 0), RATE(0, 1), FLOW(0, QK_NONE), FLOW(1, 4) };
        QWorld *w = balance(e, 5, guarded, qi_top());
        stays_at_balance(w);
        qw_free(w);
    }
    /* The kernel owns no loop, and it has only the gain of its leak: another kernel owns the loop. The gain
     * has no bound, so the kernel watches the leak. */
    {
        const QkRateGain e[] = { FLOW(0, QK_NONE), FLOW(1, 4) };
        QWorld *w = balance(e, 2, guarded, qi_top());
        stays_at_balance(w);
        qw_free(w);
    }
    /* A watched flow gets a cap. When its gains guard it again, the cap goes, and a later watch starts with
     * no cap: at the balance the steps then grow, and 100000 s need few steps. */
    {
        const QkRateGain e[] = { LOOP(0, 0, 0, 4, true), RATE(0, 0), RATE(0, 1), FLOW(0, QK_NONE), FLOW(1, 4) };
        uint64_t counts[2];
        for (int clean = 0; clean < 2; clean++) {
            QWorld *w = balance(e, 5, guarded, clean ? qi_point(10000000000) : qi_top());
            OK(qw_run(w, TICKS(2000)));
            OK(qw_input(w, "tank.gain", qi_point(10000000000)));               /* 0.01 per second: guarded */
            OK(qw_input(w, "tank.inflow", qi_point(1000000000000)));            /* a new balance of 0.1 m^3 */
            OK(qw_run(w, TICKS(4000)));
            OK(qw_input(w, "tank.gain", qi_top()));                              /* watched again */
            uint64_t before = qw_boundaries(w);
            OK(qw_run(w, TICKS(104000)));
            counts[clean] = qw_boundaries(w) - before;
            CHECK(llabs(qw_get(w, "tank.volume").lo - 100000000) <= 20);
            qw_free(w);
        }
        /* the world that was watched first needs no more steps than the world that was guarded first */
        CHECK(counts[0] <= counts[1] + counts[1] / 10);
    }
}

/* A gain of any scale and size is no problem for the arithmetic (quad-zfr):
 * a gain and a bound stop at 4 per tick, and the step is one tick then. */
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
        /* a loop of two stocks: each gain is the same large slot, also for the rule of the swing */
        const QkRateGain gains[] = { LOOP(0, 0, 0, 3, true), LOOP(0, 0, 1, 3, true), LOOP(0, 1, 0, 3, false), LOOP(0, 1, 1, 3, true),
                                     LOOP(1, 0, 0, 3, false), RATE(0, 0), RATE(1, 0), FLOW(0, QK_NONE) };
        const bool guarded[] = { true };
        QWorld *w = watched_new(1, -6);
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
        QkKernel *k = qk_rate_new_gains(slots, 4, moves, 1, gains, 8, guarded);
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

/* The size rule (quad-lp5): for a stock with a value and a net flow, a step
 * moves the stock by at most a half of its size, or by one quantum for an
 * empty stock. A constant drain of 0.01 m^3/s on 1 m^3: the flow does not
 * follow the stock, so the volume crosses zero by design. The rule makes the
 * steps shorter near zero, and the stock does not stall there. */
#define LEVEL(l, r, s) { QK_GAIN_LEVEL, l, r, QK_NONE, s, QK_NONE, false }
#define NET(l, r, s)   { QK_GAIN_NET, l, r, QK_NONE, s, QK_NONE, false }
void test_rate_size_rule(void)
{
    const QkSlot slots[] = {
        { "outflow", QK_IN, "m^3/s", -15, ANY },   { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "volume", QK_STOCK, "m^3", -9, ANY },    { "gain", QK_IN, "s^-1", -12, ANY },
        { "net", QK_IN, "m^3/s", -15, ANY },       { "out", QK_OUT, "m^3", -9, ANY },
    };
    const QkRateTransfer moves[] = { { "leak", 0, 1, 2, QK_NONE, QK_NONE } };
    const bool guarded[] = { true };
    /* a value and a net flow come in pairs, for a stock of a loop with gains, and a value is not an OUT slot */
    const QkRateGain no_net[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), LEVEL(0, 0, 2) };
    const QkRateGain no_level[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), NET(0, 0, 0) };
    const QkRateGain far_row[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), LEVEL(0, 1, 2), NET(0, 1, 0) };
    const QkRateGain far_loop[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), LEVEL(1, 0, 2), NET(1, 0, 0) };
    const QkRateGain out_slot[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), LEVEL(0, 0, 5), NET(0, 0, 0) };
    const QkRateGain two[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), LEVEL(0, 0, 2), LEVEL(0, 0, 4), NET(0, 0, 0), NET(0, 0, 4) };
    const QkRateGain *bad[] = { no_net, no_level, far_row, far_loop, out_slot, two };
    const uint32_t nbad[] = { 4, 4, 5, 5, 5, 7 };
    for (int b = 0; b < 6; b++) CHECK(qk_rate_new_gains(slots, 6, moves, 1, bad[b], nbad[b], guarded) == NULL);

    /* case 0: no size rule. 1: the size rule with the flow of the kernel. 2: a net flow two times larger, as
     * if another kernel takes from the stock also */
    uint64_t steps[3] = { 0, 0, 0 };
    for (int c = 0; c < 3; c++) {
        const QkRateGain gains[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), LEVEL(0, 0, 2), NET(0, 0, c == 2 ? 4 : 0) };
        QWorld *w = watched_new(1, -6);
        QwKind volume, flow, ratio, per;
        QwPhen p;
        OK(qw_kind(w, "volume", "m^3", -9, true, &volume));
        OK(qw_kind(w, "flow", "m^3/s", -15, false, &flow));
        OK(qw_kind(w, "ratio", "", -9, false, &ratio));
        OK(qw_kind(w, "per", "s^-1", -12, false, &per));
        OK(qw_phenomenon(w, "tank", &p));
        OK(qw_cell(w, "tank.volume", volume, qi_point(1000000000), NULL));
        OK(qw_cell(w, "tank.outflow", flow, qi_point(10000000000000), NULL));     /* 0.01 m^3/s */
        OK(qw_cell(w, "tank.tolerance", ratio, qi_point(10000000), NULL));
        OK(qw_cell(w, "tank.gain", per, qi_point(1), NULL));                     /* 10^-12 per second: no limit */
        OK(qw_cell(w, "tank.net", flow, qi_point(-20000000000000), NULL));       /* the size counts, and not the sign */
        QkKernel *k = qk_rate_new_gains(slots, 5, moves, 1, gains, c ? 5 : 3, guarded);
        CHECK(k != NULL);
        if (!k) {
            qw_free(w);
            continue;
        }
        OK(qw_attach(w, p, k));
        OK(qw_adopt_kernel(w, k, qk_rate_free));
        /* each step moves at most half of the volume: the volume is above zero at each stop before 100 s */
        int64_t least = INT64_MAX;
        for (int t = 10; t <= 100; t += 10) {
            OK(qw_run(w, TICKS(t) - 1));
            int64_t v = qw_get(w, "tank.volume").lo;
            if (v < least) least = v;
        }
        if (c) CHECK(least > 0);
        /* the rate is constant, so each amount is exact: after 200 s the volume is -1 m^3 */
        OK(qw_run(w, TICKS(200)));
        CHECK_I64(qw_get(w, "tank.volume").lo, -1000000000);
        steps[c] = qw_boundaries(w);
        qw_free(w);
    }
    /* With no rule a constant rate takes long steps. With the rule the steps halve on the way to zero and
     * grow by a half after it: about 30 + 50 steps. A larger net flow gives shorter steps */
    CHECK(steps[0] < 40);
    CHECK(steps[1] > 60 && steps[1] < 200);
    CHECK(steps[2] > steps[1] && steps[2] < 400);
}

/* The size rule and the parts of the limit of a loop that came after it
 * (quad-b26, quad-k77). The value and the net flow have the scales of their
 * slots: the balance of the gains (quad-sab) is for the gains only, so gains
 * with scales of -6 and -18 in a loop of two stocks do not change the steps of
 * the size rule. A gain with no bound counts as zero in the bound of the
 * loop, and the size rule still holds. The drain is as in
 * test_rate_size_rule: 0.01 m^3/s on 1 m^3, constant. */
void test_rate_size_rule_with_shifts(void)
{
    const QkSlot slots[] = {
        { "outflow", QK_IN, "m^3/s", -15, ANY }, { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "volume", QK_STOCK, "m^3", -9, ANY },  { "gain", QK_IN, "s^-1", -12, ANY },
        { "there", QK_IN, "s^-1", -6, ANY },     { "back", QK_IN, "s^-1", -18, ANY },
    };
    const QkRateTransfer moves[] = { { "leak", 0, 1, 2, QK_NONE, QK_NONE } };
    const bool guarded[] = { true };
    /* case 0: one stock. 1: a loop of two stocks with gains of other scales. 2: one stock, and its gain has no bound */
    uint64_t steps[3] = { 0, 0, 0 };
    for (int c = 0; c < 3; c++) {
        const QkRateGain one[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), LEVEL(0, 0, 2), NET(0, 0, 0) };
        const QkRateGain two[] = { LOOP(0, 0, 0, 3, false), LOOP(0, 0, 1, 4, false), LOOP(0, 1, 0, 5, false), RATE(0, 0),
                                   FLOW(0, 3), FLOW(0, 4), LEVEL(0, 0, 2), NET(0, 0, 0) };
        QWorld *w = watched_new(1, -6);
        QwKind volume, flow, ratio, per12, per6, per18;
        QwPhen p;
        OK(qw_kind(w, "volume", "m^3", -9, true, &volume));
        OK(qw_kind(w, "flow", "m^3/s", -15, false, &flow));
        OK(qw_kind(w, "ratio", "", -9, false, &ratio));
        OK(qw_kind(w, "per12", "s^-1", -12, false, &per12));
        OK(qw_kind(w, "per6", "s^-1", -6, false, &per6));
        OK(qw_kind(w, "per18", "s^-1", -18, false, &per18));
        OK(qw_phenomenon(w, "tank", &p));
        OK(qw_cell(w, "tank.volume", volume, qi_point(1000000000), NULL));
        OK(qw_cell(w, "tank.outflow", flow, qi_point(10000000000000), NULL));     /* 0.01 m^3/s */
        OK(qw_cell(w, "tank.tolerance", ratio, qi_point(10000000), NULL));
        OK(qw_cell(w, "tank.gain", per12, c == 2 ? qi_top() : qi_point(1), NULL));
        OK(qw_cell(w, "tank.there", per6, qi_point(1), NULL));                   /* 10^-6 per second at scale -6 */
        OK(qw_cell(w, "tank.back", per18, qi_point(1), NULL));                   /* 10^-18 per second at scale -18 */
        QkKernel *k = c == 1 ? qk_rate_new_gains(slots, 6, moves, 1, two, 8, guarded) : qk_rate_new_gains(slots, 6, moves, 1, one, 5, guarded);
        CHECK(k != NULL);
        if (!k) {
            qw_free(w);
            continue;
        }
        OK(qw_attach(w, p, k));
        OK(qw_adopt_kernel(w, k, qk_rate_free));
        int64_t least = INT64_MAX;
        for (int t = 10; t <= 100; t += 10) {
            OK(qw_run(w, TICKS(t) - 1));
            int64_t v = qw_get(w, "tank.volume").lo;
            if (v < least) least = v;
        }
        CHECK(least > 0);
        OK(qw_run(w, TICKS(200)));
        CHECK_I64(qw_get(w, "tank.volume").lo, -1000000000);
        steps[c] = qw_boundaries(w);
        qw_free(w);
    }
    /* the size rule gives the same steps in each case */
    CHECK(steps[0] > 60 && steps[0] < 200);
    CHECK(steps[1] == steps[0]);
    CHECK(steps[2] == steps[0]);
}

/* quad-4tl: a net flow with no bound, as a sum that does not fit its cell, does not turn the size rule off. The
 * kernel then takes the flows of its own transfers on the stock (QK_GAIN_OWN). The drain is as in
 * test_rate_size_rule. Case 0: the net flow has no bound and the kernel names its transfer: the same steps as
 * with a net flow. Case 1: a net flow. Case 2: no bound and no transfer named: no rule, long steps. An entry
 * QK_GAIN_OWN needs a value of its stock. */
#define OWN(l, r, t, m) { QK_GAIN_OWN, l, r, QK_NONE, QK_NONE, t, m }
void test_rate_size_rule_without_a_net_bound(void)
{
    const QkSlot slots[] = {
        { "outflow", QK_IN, "m^3/s", -15, ANY }, { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "volume", QK_STOCK, "m^3", -9, ANY },  { "gain", QK_IN, "s^-1", -12, ANY },
        { "net", QK_IN, "m^3/s", -15, ANY },
    };
    const QkRateTransfer moves[] = { { "leak", 0, 1, 2, QK_NONE, QK_NONE } };
    const bool guarded[] = { true };
    const QkRateGain lonely[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), OWN(0, 0, 0, true) };
    const QkRateGain far_transfer[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), LEVEL(0, 0, 2), NET(0, 0, 4), OWN(0, 0, 1, true) };
    CHECK(qk_rate_new_gains(slots, 5, moves, 1, lonely, 4, guarded) == NULL);
    CHECK(qk_rate_new_gains(slots, 5, moves, 1, far_transfer, 6, guarded) == NULL);
    uint64_t steps[3] = { 0, 0, 0 };
    for (int c = 0; c < 3; c++) {
        const QkRateGain gains[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), LEVEL(0, 0, 2), NET(0, 0, 4), OWN(0, 0, 0, true) };
        QWorld *w = watched_new(1, -6);
        QwKind volume, flow, ratio, per;
        QwPhen p;
        OK(qw_kind(w, "volume", "m^3", -9, true, &volume));
        OK(qw_kind(w, "flow", "m^3/s", -15, false, &flow));
        OK(qw_kind(w, "ratio", "", -9, false, &ratio));
        OK(qw_kind(w, "per", "s^-1", -12, false, &per));
        OK(qw_phenomenon(w, "tank", &p));
        OK(qw_cell(w, "tank.volume", volume, qi_point(1000000000), NULL));
        OK(qw_cell(w, "tank.outflow", flow, qi_point(10000000000000), NULL));     /* 0.01 m^3/s */
        OK(qw_cell(w, "tank.tolerance", ratio, qi_point(10000000), NULL));
        OK(qw_cell(w, "tank.gain", per, qi_point(1), NULL));
        OK(qw_cell(w, "tank.net", flow, c == 1 ? qi_point(-10000000000000) : qi_top(), NULL));
        QkKernel *k = qk_rate_new_gains(slots, 5, moves, 1, gains, c == 2 ? 5 : 6, guarded);
        CHECK(k != NULL);
        if (!k) {
            qw_free(w);
            continue;
        }
        OK(qw_attach(w, p, k));
        OK(qw_adopt_kernel(w, k, qk_rate_free));
        int64_t least = INT64_MAX;
        for (int t = 10; t <= 100; t += 10) {
            OK(qw_run(w, TICKS(t) - 1));
            int64_t v = qw_get(w, "tank.volume").lo;
            if (v < least) least = v;
        }
        if (c < 2) CHECK(least > 0);
        OK(qw_run(w, TICKS(200)));
        CHECK_I64(qw_get(w, "tank.volume").lo, -1000000000);
        steps[c] = qw_boundaries(w);
        qw_free(w);
    }
    CHECK(steps[1] > 60 && steps[1] < 200);
    CHECK(steps[0] == steps[1]);
    CHECK(steps[2] < 40);
}

/* quad-po1: the slots of a size rule. The value and the net flow are two slots, neither is a tolerance, and the
 * net flow has the dimension of the value for each second, in any text form of ADR 0009 section 10. A text with
 * a name that only the world knows cannot be read when the kernel is made, so the kernel takes it. */
void test_rate_size_rule_slots(void)
{
    const QkSlot slots[] = {
        { "outflow", QK_IN, "m^3/s", -15, ANY }, { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "volume", QK_STOCK, "m^3", -9, ANY },  { "gain", QK_IN, "s^-1", -12, ANY },
        { "temp", QK_IN, "K", 3, ANY },          { "net", QK_IN, "m^3 s^-1", -15, ANY },
        { "joule", QK_IN, "kg m^2 s^-3", -3, ANY }, { "energy", QK_IN, "J", -3, ANY },
        { "deg", QK_IN, "deg", 0, ANY },         { "degs", QK_IN, "deg/s", 0, ANY },
    };
    const QkRateTransfer moves[] = { { "leak", 0, 1, 2, QK_NONE, QK_NONE } };
    const bool guarded[] = { true };
    static const struct { uint32_t level, net; bool ok; } cases[] = {
        { 1, 3, false },   /* the value is the tolerance */
        { 2, 1, false },   /* the net flow is the tolerance */
        { 4, 2, false },   /* K and m^3 */
        { 0, 0, false },   /* one slot for both */
        { 2, 3, false },   /* m^3 and s^-1 */
        { 2, 0, true },    /* m^3 and m^3/s */
        { 2, 5, true },    /* m^3 and m^3 s^-1 */
        { 7, 6, true },    /* J and kg m^2 s^-3 */
        { 8, 9, true },    /* a base of the world: the kernel cannot read it, and it takes it */
    };
    for (size_t c = 0; c < sizeof cases / sizeof *cases; c++) {
        const QkRateGain gains[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), LEVEL(0, 0, cases[c].level), NET(0, 0, cases[c].net) };
        QkKernel *k = qk_rate_new_gains(slots, 10, moves, 1, gains, 5, guarded);
        CHECK((k != NULL) == cases[c].ok);
        qk_rate_free(k);
    }
}

/* quad-tdz: planted defects of the size rule that the other tests did not see. Each part names its defect.
 * The drains are constant, as in test_rate_size_rule, so each amount is exact, and the steps show the rule. */
static uint64_t size_rule_run(const QkSlot *slots, uint32_t nslots, const QkRateTransfer *moves, uint32_t nmoves,
                              const QkRateGain *gains, uint32_t ngains, const bool *guarded, const int64_t *start,
                              const QInterval *net, int64_t from, int64_t until)
{
    QWorld *w = watched_new(1, -6);
    QwKind volume, flow, ratio, per;
    QwPhen p;
    OK(qw_kind(w, "volume", "m^3", -9, true, &volume));
    OK(qw_kind(w, "flow", "m^3/s", -15, false, &flow));
    OK(qw_kind(w, "ratio", "", -9, false, &ratio));
    OK(qw_kind(w, "per", "s^-1", -12, false, &per));
    OK(qw_phenomenon(w, "tank", &p));
    OK(qw_cell(w, "tank.volume", volume, qi_point(start[0]), NULL));
    OK(qw_cell(w, "tank.other", volume, qi_point(start[1]), NULL));
    OK(qw_cell(w, "tank.outflow", flow, qi_point(start[2]), NULL));
    OK(qw_cell(w, "tank.tolerance", ratio, qi_point(10000000), NULL));
    OK(qw_cell(w, "tank.gain", per, qi_point(1), NULL));
    OK(qw_cell(w, "tank.net", flow, *net, NULL));
    QkKernel *k = qk_rate_new_gains(slots, nslots, moves, nmoves, gains, ngains, guarded);
    CHECK(k != NULL);
    uint64_t steps = 0;
    if (k) {
        OK(qw_attach(w, p, k));
        OK(qw_adopt_kernel(w, k, qk_rate_free));
        if (from) OK(qw_run(w, from));
        const uint64_t before = qw_boundaries(w);
        OK(qw_run(w, until));
        steps = qw_boundaries(w) - before;
    }
    qw_free(w);
    return steps;
}

void test_rate_size_rule_planted(void)
{
    const QkSlot slots[] = {
        { "outflow", QK_IN, "m^3/s", -15, ANY }, { "tolerance", QK_IN, "", -9, { 1, 1000000000 } },
        { "volume", QK_STOCK, "m^3", -9, ANY },  { "gain", QK_IN, "s^-1", -12, ANY },
        { "net", QK_IN, "m^3/s", -15, ANY },     { "other", QK_STOCK, "m^3", -9, ANY },
    };
    const QkRateTransfer one[] = { { "leak", 0, 1, 2, QK_NONE, QK_NONE } };
    const QkRateTransfer two[] = { { "leak", 0, 1, 2, QK_NONE, QK_NONE }, { "drip", 0, 1, 5, QK_NONE, QK_NONE } };
    const bool guarded[] = { true, true };
    const QInterval none = qi_top();

    /* floor100: an empty stock with a flow of one quantum each second. With a floor of one quantum, the steps
     * after the first second move one quantum, then a half of the stock: 14 steps to 200 s. A floor of 100 quanta
     * leaves only the tolerance rule, whose steps double: 9 steps */
    {
        const QkRateTransfer fill[] = { { "fill", 0, 1, QK_NONE, 2, QK_NONE } };
        const QkRateGain gains[] = { LOOP(0, 0, 0, 3, false), RATE(0, 0), FLOW(0, 3), LEVEL(0, 0, 2), NET(0, 0, 0) };
        const int64_t start[3] = { 0, 0, 1000000 };                    /* 10^-9 m^3/s */
        uint64_t steps = size_rule_run(slots, 6, fill, 1, gains, 5, guarded, start, &none, TICKS(1), TICKS(200));
        CHECK(steps >= 12 && steps < 30);              /* 14: the steps grow by a half. A floor of 100 quanta gives 9 */
    }
    /* size_only_first: a loop of two stocks, each with a rule. The first stock is large, so only the rule of
     * the second one limits the steps. lo_not_mid: a net flow that is a range gives the steps of its middle */
    {
        const QkRateGain gains[] = { LOOP(0, 0, 0, 3, true), LOOP(0, 1, 1, 3, true), RATE(0, 0), FLOW(0, 3), FLOW(1, 3),
                                     LEVEL(0, 0, 5), NET(0, 0, 0), LEVEL(0, 1, 2), NET(0, 1, 0) };
        const int64_t start[3] = { 1000000000, 1000000000000, 10000000000000 };    /* 1 m^3, 1000 m^3, 0.01 m^3/s */
        uint64_t steps = size_rule_run(slots, 6, two, 2, gains, 9, guarded, start, &none, 0, TICKS(200));
        CHECK(steps > 60 && steps < 200);
        const QkRateGain ranged[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), LEVEL(0, 0, 2), NET(0, 0, 4) };
        const QInterval range = { 1000000000000, 20000000000000 }, middle = qi_point(10500000000000);
        uint64_t a = size_rule_run(slots, 6, one, 1, ranged, 5, guarded, start, &range, 0, TICKS(200));
        uint64_t b = size_rule_run(slots, 6, one, 1, ranged, 5, guarded, start, &middle, 0, TICKS(200));
        CHECK(a > 60 && a == b);
    }
    /* pair_row and level_column: the value and the net flow of one stock have one row, and no column or `minus` */
    {
        const QkRateGain pair[] = { LOOP(0, 0, 0, 3, true), LOOP(0, 1, 1, 3, true), RATE(0, 0), FLOW(0, 3), FLOW(1, 3),
                                    LEVEL(0, 0, 2), NET(0, 1, 0) };
        const QkRateGain column[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), { QK_GAIN_LEVEL, 0, 0, 0, 2, QK_NONE, false },
                                      NET(0, 0, 0) };
        const QkRateGain minus[] = { LOOP(0, 0, 0, 3, true), RATE(0, 0), FLOW(0, 3), LEVEL(0, 0, 2),
                                     { QK_GAIN_NET, 0, 0, QK_NONE, 0, QK_NONE, true } };
        CHECK(qk_rate_new_gains(slots, 6, two, 2, pair, 7, guarded) == NULL);
        CHECK(qk_rate_new_gains(slots, 6, one, 1, column, 5, guarded) == NULL);
        CHECK(qk_rate_new_gains(slots, 6, one, 1, minus, 5, guarded) == NULL);
    }
}

/* quad-14k: the second limit of a loop of two stocks with a small trace. The unit of the sums (10^-18 per tick)
 * rounds a size below one unit up to one unit. For a trace of a few units that made |T| / (2 D) too long, and
 * for a trace below one unit it could turn the sign of the trace and give the floor of a swing with no damping.
 * The kernel now takes the trace from the gains on the diagonal in units of 10^-36 per tick, and its sign from
 * the exact sum. A mock host calls predict once, as tests/data/boundary/hunt6/bal.c does. */
static QInterval mock_vals[8];
static int64_t mock_now;
static QInterval mock_read(QkCall *c, uint32_t s) { (void) c; return mock_vals[s]; }
static int mock_transfer(QkCall *c, uint32_t t, int64_t a) { (void) c; (void) t; (void) a; return QK_HOST_OK; }
static int64_t mock_clock(QkCall *c) { (void) c; return mock_now; }
static int8_t mock_tick(QkCall *c) { (void) c; return -6; }
static void mock_log(QkCall *c, const char *m) { (void) c; (void) m; }

static int64_t mock_step(const int8_t scale[4], const int64_t value[4], const bool minus[4])
{
    static const QkHost host = { .abi_version = QK_ABI_VERSION, .size = sizeof(QkHost), .read = mock_read,
                                 .transfer = mock_transfer, .now = mock_clock, .tick_scale = mock_tick, .log = mock_log };
    QkSlot slots[8] = { { "rate", QK_IN, "m^3/s", -9, ANY }, { "tol", QK_IN, "", -9, { 1, 1000000000 } },
                        { "s0", QK_STOCK, "m^3", -9, ANY },   { "s1", QK_STOCK, "m^3", -9, ANY } };
    static const char *const names[4] = { "g00", "g01", "g10", "g11" };
    QkRateGain e[6];
    uint32_t ne = 0;
    mock_vals[0] = qi_point(1000000000);
    mock_vals[1] = qi_point(10000000);
    mock_vals[2] = mock_vals[3] = qi_point(1000000000);
    for (uint32_t i = 0; i < 4; i++) {
        slots[4 + i] = (QkSlot) { names[i], QK_IN, "s^-1", scale[i], ANY };
        mock_vals[4 + i] = qi_point(value[i]);
        if (value[i]) e[ne++] = (QkRateGain) { QK_GAIN_LOOP, 0, i / 2, i % 2, 4 + i, QK_NONE, minus[i] };
    }
    e[ne++] = (QkRateGain) RATE(0, 0);
    const QkRateTransfer t = { "t0", 0, 1, 2, QK_NONE, QK_NONE };
    QkKernel *k = qk_rate_new_gains(slots, 8, &t, 1, e, ne, NULL);
    CHECK(k != NULL);
    if (!k) return 0;
    QkInstance *inst = NULL;
    int64_t step = 0;
    if (k->create(k, &host, NULL, &inst) == QK_OK) {
        mock_now = 0;
        CHECK(k->advance(inst, NULL, 0) == QK_OK);
        mock_now = (int64_t) 1 << 61;
        QkPrediction p;
        CHECK(k->predict(inst, NULL, &p) == QK_OK);
        step = p.horizon - mock_now;
        k->destroy(inst);
    }
    qk_rate_free(k);
    return step;
}

void test_rate_swing_with_a_small_trace(void)
{
    /* T = -2.5 × 10^-18 per tick and D = 10^-28 per tick²: the limit |T| / (2 D) is 1.25 × 10^10 ticks. With a
     * trace of 3 units it was 1.5 × 10^10 */
    {
        const int8_t scale[4] = { -13, -9, -9, 0 };
        const int64_t value[4] = { 25, 10, 10, 0 };
        const bool minus[4] = { true, false, true, false };
        int64_t step = mock_step(scale, value, minus);
        CHECK(step >= 12400000000 && step <= 12600000000);
    }
    /* case 3281 of bal.c: T = 1.3 × 10^-23 - 3.0 × 10^-21 per tick, two parts below one unit. Rounded up they
     * were +1 and -1, the trace 0, and the step the floor of 1.5 × 10^14 ticks. The exact step is 3.517 × 10^11 */
    {
        const int8_t scale[4] = { -22, -22, -25, -15 };
        const int64_t value[4] = { 130317, 301351560256, 1409278535919466, 3 };
        const bool minus[4] = { false, false, true, true };
        int64_t step = mock_step(scale, value, minus);
        CHECK(step >= 330000000000 && step <= 352000000000);   /* 3.418e11: D rounds up, so the step is a little shorter */
    }
    /* case 789 of bal.c with gains of 10^-35 to 10^6 per second: T = -2.8 × 10^-41 per tick, below one unit of
     * 10^-36. The exact limit is below one tick. The fine trace is 0, and its sign still makes the swing damped:
     * one tick, and not the floor of 10^16 ticks */
    {
        const int8_t scale[4] = { -50, -47, 3, 0 };
        const int64_t value[4] = { 2821768685019915, 141399772176739, 1672, 0 };
        const bool minus[4] = { true, true, false, false };
        CHECK(mock_step(scale, value, minus) == 1);
    }
}

/* --- planted defects of the sixth hunt (quad-tdz) -------------------------------------------------------- */

/* A world for a test of one kernel: the phenomenon tank, and one cell of a kind of its own for each entry */
typedef struct { const char *path, *dim; int scale; bool conserved; QInterval value; } TCell;

static QWorld *cells_world(const TCell *cells, size_t n, QwPhen *p)
{
    QWorld *w = watched_new(1, -6);
    OK(qw_phenomenon(w, "tank", p));
    for (size_t i = 0; i < n; i++) {
        char name[32];
        QwKind kind;
        snprintf(name, sizeof name, "kind%zu", i);
        OK(qw_kind(w, name, cells[i].dim, cells[i].scale, cells[i].conserved, &kind));
        OK(qw_cell(w, cells[i].path, kind, cells[i].value, NULL));
    }
    return w;
}

/* Runs the kernel k on the world w to `at` s, sets the cell `path` to `value`, and gives the count of steps
 * from `at` to `until` s */
static uint64_t steps_after_input(QWorld *w, QwPhen p, QkKernel *k, int at, const char *path, QInterval value, int until)
{
    CHECK(k != NULL);
    if (!k) return 0;
    OK(qw_attach(w, p, k));
    OK(qw_adopt_kernel(w, k, qk_rate_free));
    OK(qw_run(w, TICKS(at)));
    OK(qw_input(w, path, value));
    const uint64_t before = qw_boundaries(w);
    OK(qw_run(w, TICKS(until)));
    return qw_boundaries(w) - before;
}

/* A mock host that calls predict once (as tests/data/boundary/hunt6/bal.c does), for the slots `slots` with
 * the values `vals`. The result is the step in ticks */
static int64_t mock_predict(const QkSlot *slots, const QInterval *vals, uint32_t nslots, const QkRateGain *e, uint32_t ne,
                            const QkRateTransfer *t)
{
    static const QkHost host = { .abi_version = QK_ABI_VERSION, .size = sizeof(QkHost), .read = mock_read,
                                 .transfer = mock_transfer, .now = mock_clock, .tick_scale = mock_tick, .log = mock_log };
    for (uint32_t i = 0; i < nslots; i++) mock_vals[i] = vals[i];
    QkKernel *k = qk_rate_new_gains(slots, nslots, t, 1, e, ne, NULL);
    CHECK(k != NULL);
    if (!k) return 0;
    QkInstance *inst = NULL;
    int64_t step = 0;
    if (k->create(k, &host, NULL, &inst) == QK_OK) {
        mock_now = 0;
        CHECK(k->advance(inst, NULL, 0) == QK_OK);
        mock_now = (int64_t) 1 << 61;
        QkPrediction pr;
        CHECK(k->predict(inst, NULL, &pr) == QK_OK);
        step = pr.horizon - mock_now;
        k->destroy(inst);
    }
    qk_rate_free(k);
    return step;
}

#define TOL(l, s) { QK_GAIN_TOL, l, QK_NONE, QK_NONE, s, QK_NONE, false }

void test_rate_planted_round_7(void)
{
    /* rd_w2 and rd_true2: a rate of 1.2e-9 m^3/s (scale -18) for 1000 s, then the range [-1e-9, 0]. Zero is one
     * end, and one tick moves 1000 quanta, so it is the state of the stall. But the change, 1.7e-9, is wider
     * than the range: it is real, and the steps after it are short. A change of 0.9e-9 from 4e-10 is the turn
     * of the middle around zero: the kernel keeps its long step */
    for (int c = 0; c < 2; c++) {
        const QkSlot slots[] = { { "rate", QK_IN, "m^3/s", -18, ANY }, { "tol", QK_IN, "", -9, { 1, 1000000000 } },
                                 { "volume", QK_STOCK, "m^3", -18, ANY } };
        const QkRateTransfer leak = { "leak", 0, 1, 2, QK_NONE, QK_NONE };
        const TCell cells[] = { { "tank.rate", "m^3/s", -18, false, qi_point(c ? 400000000 : 1200000000) },
                                { "tank.tol", "", -9, false, qi_point(10000000) },
                                { "tank.volume", "m^3", -18, true, qi_point(1000000000000000000) } };
        QwPhen p;
        QWorld *w = cells_world(cells, 3, &p);
        const QInterval range = { -1000000000, 0 };
        uint64_t steps = steps_after_input(w, p, qk_rate_new(slots, 3, &leak, 1), 1000, "tank.rate", range, 1100);
        if (c) CHECK(steps <= 2);
        else CHECK(steps >= 3);
        qw_free(w);
    }
    /* rd_noshift2: a reaction whose product 9e18 does not fit 2^62: the kernel keeps the flow divided by 2. The
     * ratio turns from [0, 2] to [-2, 0]. At the larger end one tick moves 1.8 quanta of the stock (0.9 without
     * the shift), so it is the state of the stall, and the turn is no change */
    {
        const QkSlot slots[] = { { "rate", QK_IN, "mol/s", -9, ANY }, { "tol", QK_IN, "", -9, { 1, 1000000000 } },
                                 { "stock", QK_STOCK, "mol", 0, ANY }, { "ratio", QK_IN, "", -4, ANY } };
        const QkRateTransfer burn = { "burn", 0, 1, 2, QK_NONE, 3 };
        const TCell cells[] = { { "tank.rate", "mol/s", -9, false, qi_point(9000000000000000000) },
                                { "tank.tol", "", -9, false, qi_point(10000000) },
                                { "tank.stock", "mol", 0, true, qi_point(1000000000000000) },
                                { "tank.ratio", "", -4, false, (QInterval) { 0, 2 } } };
        QwPhen p;
        QWorld *w = cells_world(cells, 4, &p);
        const QInterval turned = { -2, 0 };
        QkKernel *k = qk_rate_new(slots, 4, &burn, 1);
        CHECK(k != NULL);
        if (k) {
            OK(qw_attach(w, p, k));
            OK(qw_adopt_kernel(w, k, qk_rate_free));
            OK(qw_run(w, TICKS(1000)));
            OK(qw_input(w, "tank.ratio", turned));
            const uint64_t before = qw_boundaries(w);
            OK(qw_run(w, TICKS(1100)));
            CHECK(qw_boundaries(w) - before <= 2);
        }
        qw_free(w);
    }
    /* fk_dir: the product of a reaction grows from 4.6e18 to 4.65e18, above 2^62, and the kept flow takes the
     * shift 1. The change is 1 %, so the step after it is about as long as the time before it */
    {
        const QkSlot slots[] = { { "rate", QK_IN, "m^3/s", -9, ANY }, { "tol", QK_IN, "", -9, { 1, 1000000000 } },
                                 { "volume", QK_STOCK, "m^3", -9, ANY }, { "ratio", QK_IN, "", -9, ANY } };
        const QkRateTransfer burn = { "burn", 0, 1, 2, QK_NONE, 3 };
        const TCell cells[] = { { "tank.rate", "m^3/s", -9, false, qi_point(1000000000) },
                                { "tank.tol", "", -9, false, qi_point(10000000) },
                                { "tank.volume", "m^3", -9, true, qi_point(1000000000000000000) },
                                { "tank.ratio", "", -9, false, qi_point(4600000000) } };
        QwPhen p;
        QWorld *w = cells_world(cells, 4, &p);
        uint64_t steps = steps_after_input(w, p, qk_rate_new(slots, 4, &burn, 1), 1000, "tank.ratio",
                                           qi_point(4650000000), 1100);
        CHECK(steps <= 2);
        qw_free(w);
    }
    /* lt_hi and lt_noltol2: a loop of two stocks that swings with no damping. The second limit is the floor
     * tolerance / root(D), here a tolerance of 1 in units of 10^-9 is one tick. The tolerance of the loop is the
     * smallest end of its range: 0.001, not 0.5. With an entry QK_GAIN_TOL the kernel takes the tolerances of the
     * loop, and not the smaller one of its own transfer */
    for (int c = 0; c < 2; c++) {
        const QkSlot slots[] = { { "rate", QK_IN, "m^3/s", -9, ANY }, { "tol", QK_IN, "", -9, ANY },
                                 { "s0", QK_STOCK, "m^3", -9, ANY },   { "s1", QK_STOCK, "m^3", -9, ANY },
                                 { "g01", QK_IN, "s^-1", -12, ANY },   { "g10", QK_IN, "s^-1", -12, ANY },
                                 { "looptol", QK_IN, "", -9, ANY } };
        const QInterval vals[] = { qi_point(1000000000), qi_point(c ? 100000 : 10000000), qi_point(1000000000), qi_point(1000000000),
                                   qi_point(1000000000), qi_point(1000000000),
                                   c ? qi_point(10000000) : (QInterval) { 1000000, 500000000 } };
        const QkRateGain e[] = { LOOP(0, 0, 1, 4, false), LOOP(0, 1, 0, 5, true), RATE(0, 0), TOL(0, 6) };
        const QkRateTransfer t = { "t0", 0, 1, 2, QK_NONE, QK_NONE };
        const int64_t step = mock_predict(slots, vals, 7, e, 4, &t);
        if (c) CHECK(step >= 9900000 && step <= 10100000);    /* 0.01 of the loop, not 0.0001 of the transfer */
        else CHECK(step >= 990000 && step <= 1010000);        /* 0.001, not 0.5 */
    }
    /* mf_minus and mf_ratio: a net flow with no bound. The kernel adds its own flows on the stock with their
     * signs and ratios: a fill of 0.01 and a drain of 0.02 m^3/s are a net flow of 0.01, and a drain of 0.01
     * m^3/s times the ratio 3 is 0.03. The steps are those of a net flow with that value */
    for (int c = 0; c < 2; c++) {
        uint64_t steps[2] = { 0, 0 };
        for (int bound = 0; bound < 2; bound++) {
            const QkSlot slots[] = { { "inflow", QK_IN, "m^3/s", -15, ANY }, { "outflow", QK_IN, "m^3/s", -15, ANY },
                                     { "tol", QK_IN, "", -9, { 1, 1000000000 } }, { "volume", QK_STOCK, "m^3", -9, ANY },
                                     { "gain", QK_IN, "s^-1", -12, ANY },      { "net", QK_IN, "m^3/s", -15, ANY },
                                     { "ratio", QK_IN, "", -9, ANY } };
            const QkRateTransfer two[] = { { "fill", 0, 2, QK_NONE, 3, QK_NONE }, { "drain", 1, 2, 3, QK_NONE, c ? 6 : QK_NONE } };
            const QInterval net = bound ? qi_point(c ? -30000000000000 : -10000000000000) : qi_top();
            const TCell cells[] = { { "tank.inflow", "m^3/s", -15, false, qi_point(c ? 0 : 10000000000000) },
                                    { "tank.outflow", "m^3/s", -15, false, qi_point(c ? 10000000000000 : 20000000000000) },
                                    { "tank.tol", "", -9, false, qi_point(10000000) },
                                    { "tank.volume", "m^3", -9, true, qi_point(1000000000) },
                                    { "tank.gain", "s^-1", -12, false, qi_point(1) },
                                    { "tank.net", "m^3/s", -15, false, net },
                                    { "tank.ratio", "", -9, false, qi_point(3000000000) } };
            const QkRateGain e[] = { LOOP(0, 0, 0, 4, true), RATE(0, 0), RATE(0, 1), FLOW(0, 4), FLOW(1, 4),
                                     LEVEL(0, 0, 3), NET(0, 0, 5), OWN(0, 0, 0, false), OWN(0, 0, 1, true) };
            const bool guarded[] = { true, true };
            QwPhen p;
            QWorld *w = cells_world(cells, 7, &p);
            QkKernel *k = qk_rate_new_gains(slots, 7, two, 2, e, 9, guarded);
            CHECK(k != NULL);
            if (k) {
                OK(qw_attach(w, p, k));
                OK(qw_adopt_kernel(w, k, qk_rate_free));
                OK(qw_run(w, TICKS(200)));
                steps[bound] = qw_boundaries(w);
            }
            qw_free(w);
        }
        CHECK(steps[1] > 40 && steps[0] == steps[1]);
    }
}

/* fm_noratio (quad-tdz): the noise rule of a watched flow of a reaction. The rate goes one quantum up and down
 * each 10 s, and the ratio is 1000. Over 10 s that change moves 0.01 quanta of the stock: it is noise, and not a
 * turn. Without the ratio in the change of the flow it moved 10 quanta, two turns gave a cap of half the step,
 * and the steps became short */
void test_rate_noise_of_a_reaction(void)
{
    const QkSlot slots[] = { { "rate", QK_IN, "mol/s", -15, ANY }, { "tol", QK_IN, "", -9, { 1, 1000000000 } },
                             { "volume", QK_STOCK, "m^3", -9, ANY }, { "ratio", QK_IN, "m^3/mol", 0, ANY } };
    const QkRateTransfer burn = { "burn", 0, 1, 2, QK_NONE, 3 };
    const TCell cells[] = { { "tank.rate", "mol/s", -15, false, qi_point(1000) },
                            { "tank.tol", "", -9, false, qi_point(900000000) },
                            { "tank.volume", "m^3", -9, true, qi_point(1000000000) },
                            { "tank.ratio", "m^3/mol", 0, false, qi_point(1000) } };
    QwPhen p;
    QWorld *w = cells_world(cells, 4, &p);
    QkKernel *k = qk_rate_new(slots, 4, &burn, 1);
    CHECK(k != NULL);
    if (k) {
        OK(qw_attach(w, p, k));
        OK(qw_adopt_kernel(w, k, qk_rate_free));
        for (int t = 10; t <= 400; t += 10) {
            OK(qw_run(w, TICKS(t)));
            OK(qw_input(w, "tank.rate", qi_point(t / 10 % 2 ? 1001 : 1000)));
        }
        CHECK(qw_boundaries(w) < 80);                  /* 64, and 100 with the change of the flow taken as the change of the rate */
    }
    qw_free(w);
}
