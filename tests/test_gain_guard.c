#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "quad/ir.h"
#include "quad/kernels.h"
#include "quad/network.h"
#include "quad/world.h"
#include "test.h"

/* The guards of a flow (ADR 0025): the propagators of the gain pass are one
 * way (quad-z4e), and a rate that only inequalities bound is watched
 * (quad-phs). */

#define OK(x) CHECK((x) == QW_OK)

#define HAS(text, part)                                                                \
    do {                                                                               \
        const char *t_ = (text), *p_ = (part);                                         \
        t_checks++;                                                                    \
        if (!strstr(t_, p_)) {                                                         \
            t_failures++;                                                              \
            fprintf(stderr, "%s:%d:\n  got    %s\n  wanted a text with %s\n", __FILE__, __LINE__, t_, p_); \
        }                                                                              \
    } while (0)

static QIr *compile(const char *text)
{
    const char *name = "guard.quad";
    char *diag = NULL;
    QIr *ir = qi_compile(&name, &text, 1, NULL, &diag);
    CHECK(ir != NULL);
    if (!ir) fprintf(stderr, "%s", diag);
    free(diag);
    return ir;
}

static QWorld *build(const QIr *ir)
{
    QWorld *w = NULL;
    char *error = NULL;
    QwStatus s = qi_instantiate(ir, 1, NULL, &w, &error);
    CHECK(s == QW_OK && w != NULL);
    if (error) fprintf(stderr, "  %s\n", error);
    free(error);
    return w;
}

/* build with the watchdog of tests/watch.c: a defect that stalls the run fails at once (quad-tdz) */
static QWorld *build_watched(const QIr *ir)
{
    QWorld *w = build(ir);
    if (w) CHECK(t_steps(w, 300000));
    return w;
}

/* Seconds in ticks of the world of `ir`. */
static int64_t ticks(const QIr *ir, int64_t seconds)
{
    int64_t t = seconds;
    for (int k = ir->tick_scale; k < 0; k++) t *= 10;
    return t;
}

/* A value in quanta of 10^-9, as a number. */
static double nano(QWorld *w, const char *path)
{
    QInterval v = qw_get(w, path);
    return (double) v.lo * 1e-9;
}

/* True if got is within `part` of want. */
static bool near(double got, double want, double part)
{
    bool ok = fabs(got - want) <= part * fabs(want);
    if (!ok) fprintf(stderr, "  %.9g, and the exact value is %.9g\n", got, want);
    return ok;
}

/* A tank with water and salt. Brine comes in, and the outflow takes salt at
 * the strength of the tank. The strength is salt / water, so a gain of the
 * wash divides by the water. */
#define SALT(water, inflow)                                                                         \
    "%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"                                 \
    "%mass:   { dimension: \"kg\", scale: -9, conserved: true }\n"                                  \
    "%conc:   { dimension: \"kg/m^3\", scale: -9 }\n"                                               \
    "#Tank: #Phenomenon & {\n"                                                                      \
    "    water: %volume, salt: %mass\n"                                                             \
    "    empties: %time\n"                                                                          \
    "    inflow: %volume / %time, brine: %conc\n"                                                   \
    "    saltin: %mass / %time\n"                                                                   \
    "    feed: .saltin == .brine * .inflow\n"                                                       \
    "    outflow: %volume / %time\n"                                                                \
    "    speed: .outflow == .water / .empties\n"                                                    \
    "    strength: %conc\n"                                                                         \
    "    mix: .strength == .salt / .water\n"                                                        \
    "    saltout: %mass / %time\n"                                                                  \
    "    carry: .saltout == .strength * .outflow\n"                                                 \
    "    tap:   #Interaction & { sink: .water, rate: .inflow, conserved: false }\n"                 \
    "    leak:  #Interaction & { source: .water, rate: .outflow, conserved: false }\n"              \
    "    dose:  #Interaction & { sink: .salt, rate: .saltin, conserved: false }\n"                  \
    "    wash:  #Interaction & { source: .salt, rate: .saltout, conserved: false }\n"               \
    "}\n"                                                                                           \
    "tank: #Tank & { water: " water ", salt: 0kg, empties: 100s, inflow: " inflow ", brine: 30kg/m^3 }\n"

/* quad-z4e. The tank is empty at the start, so the gain of the wash divides
 * by a water of 0 m^3. As a relation, the quotient z = x / y is x = z × y,
 * with a constant x that is not zero: it cannot hold, and the run stopped at
 * 0 s. A one-way propagator gives a gain with no bound there, and the kernel
 * watches the flows on the salt. The exact values: water = 0.2 (1 - e^(-t/100))
 * and salt = 6 (1 - e^(-t/100)), so the strength is 30 kg/m^3. */
void test_gain_divides_by_an_empty_stock(void)
{
    QIr *ir = compile(SALT("0m^3", "0.002m^3/s"));
    if (!ir) return;
    /* each propagator of the gain pass is one way, and the text of the IR shows it */
    uint32_t oneway = 0;
    for (uint32_t i = 0; i < ir->nprops; i++) {
        const bool gain = strstr(ir->props[i].name, ".gain.") != NULL;
        CHECK(ir->props[i].oneway == gain);
        oneway += ir->props[i].oneway;
    }
    CHECK(oneway > 0);
    char *text = qi_text(ir);
    HAS(text, ", one way: tank.wash.gain.source.2 = tank.wash.gain.source.1 / tank.water\n");
    HAS(text, "  tank.water: narrowed by P4, P5; read by P8, K0; transferred by K0\n");
    free(text);
    QWorld *w = build_watched(ir);
    if (w) {
        /* at the start, the size of the salt divided by the water has no bound */
        OK(qw_run(w, 0));
        QInterval over = qw_get(w, "tank.wash.gain.source.2");
        CHECK(over.lo == Q_NINF && over.hi == Q_INF);
        QInterval gain;
        for (int64_t t = 100; t <= 1000; t += 100) {
            OK(qw_run(w, ticks(ir, t)));
            const double part = 1 - exp(-(double) t / 100);
            CHECK(near(nano(w, "tank.water"), 0.2 * part, 0.01));
            CHECK(near(nano(w, "tank.salt"), 6 * part, 0.01));
            QInterval s = qw_get(w, "tank.strength");
            CHECK(s.lo > 29700000000 && s.hi < 30300000000);
        }
        /* with water in the tank, the gain of the wash has a bound: 1 / 100 s */
        gain = qw_get(w, "tank.wash.gain.source");
        CHECK(gain.lo > 9900000000 && gain.hi < 10100000000);
    }
    qw_free(w);
    qi_free(ir);
}

/* quad-z4e, the second input. The tank drains, and the water comes to 0 m^3
 * at about 2000 s. The run stopped there. Now it goes on, and the water stays
 * at 0 m^3. The exact water is 0.1 e^(-t/100). */
void test_gain_after_a_stock_runs_empty(void)
{
    QIr *ir = compile(SALT("0.1m^3", "0m^3/s"));
    if (!ir) return;
    QWorld *w = build_watched(ir), *again = build_watched(ir);
    if (w && again) {
        OK(qw_run(w, ticks(ir, 100)));
        CHECK(near(nano(w, "tank.water"), 0.1 * exp(-1.0), 0.01));
        OK(qw_run(again, ticks(ir, 100)));
        for (int64_t t = 200; t <= 4000; t += 200) {
            OK(qw_run(w, ticks(ir, t)));
            OK(qw_run(again, ticks(ir, t)));
            /* within 1 % of the water at the start */
            CHECK(fabs(nano(w, "tank.water") - 0.1 * exp(-(double) t / 100)) < 0.001);
            CHECK_I64(qw_get(w, "tank.salt").lo, 0);
        }
        CHECK_I64(qw_get(w, "tank.water").lo, 0);
        /* two worlds with the same calls have the same hash */
        CHECK(qw_hash(w) == qw_hash(again));
    }
    qw_free(w);
    qw_free(again);
    qi_free(ir);
}

/* `quad check` says ok for a content when the laws hold at the start. The
 * gains are not laws of the content, and they cannot stop a run: so a
 * content that compiles also starts. Each content here compiles, and its
 * world runs its first epoch with no contradiction. */
void test_gain_cannot_stop_the_start(void)
{
    static const char *const contents[] = {
        SALT("0m^3", "0.002m^3/s"),
        SALT("0m^3", "0m^3/s"),
        SALT("0.1m^3", "0m^3/s"),
        /* a stock below zero, in the denominator of a gain */
        SALT("-0.1m^3", "0.002m^3/s"),
    };
    for (size_t i = 0; i < sizeof contents / sizeof *contents; i++) {
        QIr *ir = compile(contents[i]);
        if (!ir) continue;
        QWorld *w = build_watched(ir);
        if (w) {
            OK(qw_run(w, 0));
            CHECK(!qn_contradicted(qw_net(w), NULL));
            OK(qw_run(w, ticks(ir, 10)));
        }
        qw_free(w);
        qi_free(ir);
    }
}

/* A gain must never narrow a cell of the content. Here the strength is
 * k × salt / water, with a range for k. The gain of the wash is
 * (k × size) / water. As relations, the quotient by a water of 0 m^3 made
 * k × size zero, and that made k zero: the field lost its range. */
void test_gain_keeps_a_range_of_the_content(void)
{
    QIr *ir = compile("%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                      "%mass:   { dimension: \"kg\", scale: -9, conserved: true }\n"
                      "%conc:   { dimension: \"kg/m^3\", scale: -9 }\n"
                      "#Tank: #Phenomenon & {\n"
                      "    water: %volume, salt: %mass, empties: %time, k: %ratio\n"
                      "    inflow: %volume / %time, brine: %conc, saltin: %mass / %time\n"
                      "    feed: .saltin == .brine * .inflow\n"
                      "    outflow: %volume / %time, speed: .outflow == .water / .empties\n"
                      "    strength: %conc, mix: .strength == .k * .salt / .water\n"
                      "    saltout: %mass / %time, carry: .saltout == .strength * .outflow\n"
                      "    tap:   #Interaction & { sink: .water, rate: .inflow, conserved: false }\n"
                      "    leak:  #Interaction & { source: .water, rate: .outflow, conserved: false }\n"
                      "    dose:  #Interaction & { sink: .salt, rate: .saltin, conserved: false }\n"
                      "    wash:  #Interaction & { source: .salt, rate: .saltout, conserved: false }\n"
                      "}\n"
                      "tank: #Tank & { water: 0m^3, salt: 0kg, empties: 100s, k: >=0 & <=2, inflow: 0m^3/s, brine: 30kg/m^3 }\n");
    if (!ir) return;
    QWorld *w = build(ir);
    if (w) {
        for (int64_t t = 0; t <= 20; t += 10) {
            OK(qw_run(w, ticks(ir, t)));
            QInterval k = qw_get(w, "tank.k");
            CHECK(k.lo == 0 && k.hi == 2000000000);
        }
    }
    qw_free(w);
    qi_free(ir);
}

/* A snapshot and its restore work with one-way propagators, and the world
 * after the restore runs as the world that did not stop. */
void test_gain_snapshot_with_one_way_propagators(void)
{
    QIr *ir = compile(SALT("0m^3", "0.002m^3/s"));
    if (!ir) return;
    QWorld *first = build_watched(ir), *second = build_watched(ir);
    if (first && second) {
        OK(qw_run(first, ticks(ir, 300)));
        void *snap = NULL;
        size_t len = 0;
        OK(qw_snapshot(first, &snap, &len));
        OK(qw_restore(second, snap, len));
        CHECK(qw_hash(second) == qw_hash(first));
        OK(qw_run(first, ticks(ir, 600)));
        OK(qw_run(second, ticks(ir, 600)));
        CHECK(qw_hash(second) == qw_hash(first));
        CHECK_I64(qw_get(second, "tank.salt").lo, qw_get(first, "tank.salt").lo);
        free(snap);
    }
    qw_free(first);
    qw_free(second);
    qi_free(ir);
}

/* The transfer `name` of a kernel. */
static const QiTransfer *transfer(const QIr *ir, const char *name)
{
    for (uint32_t k = 0; k < ir->nkernels; k++)
        for (uint32_t t = 0; t < ir->kernels[k].ntransfers; t++)
            if (!strcmp(ir->kernels[k].transfers[t].name, name)) return &ir->kernels[k].transfers[t];
    CHECK(!"no such transfer");
    return NULL;
}

/* Runs the world of `ir` in steps of one second to `until`, and checks that
 * `path` stays within `part` of `balance` from `from` seconds. */
static void holds(const QIr *ir, const char *path, double balance, double part, int64_t from, int64_t until)
{
    QWorld *w = build(ir);
    if (!w) return;
    for (int64_t t = 1; t <= until; t++) {
        OK(qw_run(w, ticks(ir, t)));
        if (t >= from) CHECK(near(nano(w, path), balance, part));
    }
    qw_free(w);
}

/* quad-phs. Only inequalities bound the rate: outflow >= base + volume /
 * empties - 1 m^3/s, and outflow <= base + volume / empties + 1 m^3/s. The
 * kernel takes the middle of the range, so the rate follows the volume with
 * the gain 1 / 0.005 s. No propagator of + - * / or = computes the rate, so
 * the flow had no gain and no watch: the volume swung between -0.47 and
 * 0.71 m^3. The balance is 0.0005 m^3. */
void test_gain_rate_that_inequalities_bound(void)
{
    QIr *ir = compile("%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                      "#Tank: #Phenomenon & {\n"
                      "    volume: %volume, empties: %time, inflow: %volume / %time, base: %volume / %time, outflow: %volume / %time\n"
                      "    lo: .outflow >= .base + .volume / .empties - 1m^3/s\n"
                      "    hi: .outflow <= .base + .volume / .empties + 1m^3/s\n"
                      "    tap:  #Interaction & { sink: .volume, rate: .inflow, conserved: false }\n"
                      "    leak: #Interaction & { source: .volume, rate: .outflow, conserved: false }\n"
                      "}\n"
                      "tank: #Tank & { volume: 1m^3, inflow: 1000.1m^3/s, base: 1000m^3/s, empties: 0.005s }\n");
    if (!ir) return;
    const QiTransfer *leak = transfer(ir, "leak"), *tap = transfer(ir, "tap");
    CHECK(leak && leak->watched);
    CHECK(tap && !tap->watched);                     /* the rate of the tap follows nothing */
    holds(ir, "tank.volume", 0.0005, 0.001, 1, 200);
    qi_free(ir);
}

/* A condition can carry a stock into a rate also (ADR 0022). The laws make
 * `near` true, so the rate is between volume / a and volume / b, and the
 * kernel takes the middle: the gain is (1/a + 1/b) / 2, about 50 per second.
 * The pass took the rate as volume / a plus a difference that it took as an
 * input: a gain of 0.01 per second. The volume swung between 0.0175 and
 * 0.0232 m^3. The flow is now watched, and the volume stays at its balance
 * of 2 / (1/a + 1/b) = 0.019998 m^3. */
void test_gain_rate_that_a_condition_bounds(void)
{
    QIr *ir = compile("%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                      "#Tank: #Phenomenon & {\n"
                      "    volume: %volume, a: %time, b: %time, inflow: %volume / %time, outflow: %volume / %time, near: bool\n"
                      "    band: .near == (.outflow >= .volume / .a && .outflow <= .volume / .b)\n"
                      "    tap:  #Interaction & { sink: .volume, rate: .inflow, conserved: false }\n"
                      "    leak: #Interaction & { source: .volume, rate: .outflow, conserved: false }\n"
                      "}\n"
                      "tank: #Tank & { volume: 1m^3, inflow: 1m^3/s, a: 100s, b: 0.01s, near: true }\n");
    if (!ir) return;
    const QiTransfer *leak = transfer(ir, "leak");
    CHECK(leak && leak->watched);
    holds(ir, "tank.volume", 2 / (1.0 / 100 + 1 / 0.01), 0.001, 10, 200);
    qi_free(ir);
    /* a law computes the rate, and a condition bounds it against the volume: the walk from the rate does not
     * meet the cell that the condition tests, and the flow is watched all the same */
    ir = compile("%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                 "#Tank: #Phenomenon & {\n"
                 "    volume: %volume, empties: %time, b: %time, outflow: %volume / %time, ok: bool\n"
                 "    speed: .outflow == .volume / .empties, cap: .ok == (.outflow <= .volume / .b)\n"
                 "    leak: #Interaction & { source: .volume, rate: .outflow, conserved: false }\n"
                 "}\n"
                 "tank: #Tank & { volume: 1m^3, empties: >=90s & <=110s, b: 100s, ok: true }\n");
    if (ir) {
        const QiTransfer *t = transfer(ir, "leak");
        CHECK(t && t->watched);
    }
    qi_free(ir);
}

/* A bound against a constant follows nothing, so it does not make a flow
 * watched: an inequality with a field that has a value, and a condition
 * that compares the rate with a number or such a field. */
void test_gain_bound_by_a_constant(void)
{
    static const char *const laws[] = {
        "limit: .outflow <= .most",
        "limit: .most >= .outflow",
        "limit: .ok == (.outflow <= 1m^3/s)",
        "limit: .ok == (.outflow <= .most && .outflow >= 0m^3/s)",
    };
    for (size_t i = 0; i < sizeof laws / sizeof *laws; i++) {
        char text[2048];
        snprintf(text, sizeof text,
                 "%%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                 "#Tank: #Phenomenon & {\n"
                 "    volume: %%volume, empties: %%time, inflow: %%volume / %%time, most: %%volume / %%time\n"
                 "    outflow: %%volume / %%time, ok: bool\n"
                 "    speed: .outflow == .volume / .empties\n"
                 "    %s\n"
                 "    tap:  #Interaction & { sink: .volume, rate: .inflow, conserved: false }\n"
                 "    leak: #Interaction & { source: .volume, rate: .outflow, conserved: false }\n"
                 "}\n"
                 "tank: #Tank & { volume: 0.1m^3, empties: 100s, inflow: 0.002m^3/s, most: 1m^3/s, ok: true }\n",
                 laws[i]);
        QIr *ir = compile(text);
        if (!ir) continue;
        const QiTransfer *leak = transfer(ir, "leak");
        CHECK(leak && !leak->watched && leak->gain[0] != QI_NONE);
        qi_free(ir);
    }
    /* a field with no value is not a constant: the application can give it any value */
    QIr *ir = compile("%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                      "#Tank: #Phenomenon & {\n"
                      "    volume: %volume, empties: %time, outflow: %volume / %time, most: %volume / %time\n"
                      "    speed: .outflow == .volume / .empties, limit: .most >= .outflow\n"
                      "    leak: #Interaction & { source: .volume, rate: .outflow, conserved: false }\n"
                      "}\n"
                      "tank: #Tank & { volume: 0.1m^3, empties: 100s }\n");
    if (ir) {
        const QiTransfer *leak = transfer(ir, "leak");
        CHECK(leak && leak->watched);
    }
    qi_free(ir);
}

/* --- defects that an independent hunt planted, and that no test found ---------------------------------- */

static char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *s = malloc((size_t) n + 1);
    size_t got = s ? fread(s, 1, (size_t) n, f) : 0;
    fclose(f);
    if (s) s[got] = 0;
    return s;
}

/* The arithmetic of a gain did not fit: the change of the rate had the
 * scale 120, and the quotient by a time in 10^-9 s needed the scale 129. The
 * pass gave "unknown" (G_FAIL), so the flow was watched, and it had no gain.
 * An inner value of the gain has 18 digits now (ADR 0028), so the arithmetic
 * fits, and the flow has its gain: k^2 / empties, which is 0. */
void test_gain_unknown_makes_a_flow_watched(void)
{
    QIr *ir = compile("%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                      "%huge: { dimension: \"1\", scale: 60 }\n"
                      "%fine: { dimension: \"s\", scale: -9 }\n"
                      "#Tank: #Phenomenon & {\n"
                      "    volume: %volume, empties: %fine, k: %huge, outflow: %volume / %time\n"
                      "    speed: .outflow == .k * (.k * .volume) / .empties\n"
                      "    leak: #Interaction & { source: .volume, rate: .outflow, conserved: false }\n"
                      "}\n"
                      "tank: #Tank & { volume: 0m^3, empties: 100s, k: 0 }\n");
    if (!ir) return;
    const QiTransfer *leak = transfer(ir, "leak");
    CHECK(leak && !leak->watched && leak->gain[0] != QI_NONE);
    qi_free(ir);
}

/* A heater takes from its own store, and its rate follows the temperature
 * of a room with two models, through a port of the active model. The law of
 * each model of the room computes that temperature, and the pass does not
 * follow a law of a model of another phenomenon (ADR 0025 section 4). The
 * room makes no loop with the store, so no gain of the heater needs the
 * room: only the walk sees the law of the model, and the flow is watched. */
void test_gain_walk_stops_at_a_law_of_another_model(void)
{
    char *thermal = read_file("tests/data/elab/thermal.quad"), *detail = read_file("tests/data/elab/detail.quad");
    CHECK(thermal && detail);
    const char *names[3] = { "thermal.quad", "detail.quad", "heater.quad" };
    const char *src[3] = {
        thermal ? thermal : "", detail ? detail : "",
        "#Heater: #Phenomenon & { sees: #ThermalPort, store: %energy, gain: %conductance, power: %energy / %time,\n"
        "  law: .power == .gain * (.sees.temperature - 273.15K),\n"
        "  heat: #Interaction & { source: .store, rate: .power, conserved: false } }\n"
        "roomB: #DetailRoom & { coarse: { temperature: 293.15K, capacity: 10000J/K },\n"
        "  fine: { c0: { capacity: 2500J/K }, c1: { capacity: 2500J/K }, c2: { capacity: 2500J/K },\n"
        "          c3: { capacity: 2500J/K }, conductance: 100W/K }, spread: 0K }\n"
        "heater: #Heater & { sees: roomB.west, store: 1000000J, gain: 10W/K }\n",
    };
    char *diag = NULL;
    QIr *ir = qi_compile(names, src, 3, NULL, &diag);
    CHECK(ir != NULL);
    if (!ir) fprintf(stderr, "%s", diag);
    if (ir) {
        const QiTransfer *heat = transfer(ir, "heat");
        CHECK(heat && heat->watched);
    }
    qi_free(ir);
    free(diag);
    free(thermal);
    free(detail);
}

/* A leak takes from a tank through a port of the active model of the tank.
 * The volume of each model is one stock for the pass: the rate follows it,
 * and the flow has its gain. If the volume of the other model were a stock
 * of no kernel native.rate, the flow would be watched. The walk follows the
 * copy of one model only, so the test starts in each model. */
void test_gain_of_a_stock_behind_a_port_of_a_model(void)
{
    static const char *const starts[2][2] = { { "a", "t: #Two & { model: \"a\", a: { volume: 1m^3 }, b: {} }\n" },
                                              { "b", "t: #Two & { model: \"b\", a: {}, b: { volume: 1m^3 } }\n" } };
    for (int s = 0; s < 2; s++) {
        char content[2048], want[128];
        snprintf(content, sizeof content,
                 "%%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                 "#TankPort: #Port & { volume: %%volume }\n"
                 "#Hold: #Model & { volume: %%volume, side: #TankPort & { volume: .volume } }\n"
                 "#Two: #Phenomenon & { side: #TankPort, model: *\"a\" | text, a: #Hold, b: #Hold }\n"
                 "#Drain: #Phenomenon & { tank: #TankPort, empties: %%time, outflow: %%volume / %%time,\n"
                 "  speed: .outflow == .tank.volume / .empties,\n"
                 "  leak: #Interaction & { source: .tank.volume, rate: .outflow, conserved: false } }\n"
                 "%s"
                 "d: #Drain & { tank: t.side, empties: 100s }\n",
                 starts[s][1]);
        QIr *ir = compile(content);
        if (!ir) continue;
        const QiTransfer *leak = transfer(ir, "leak");
        CHECK(leak && !leak->watched && leak->gain[0] != QI_NONE);
        char *text = qi_text(ir);
        /* the stock is one stock for each start model: the loop names it by its first cell */
        snprintf(want, sizeof want, "    loop 0: row t.a.volume, column t.a.volume, the gain d.leak.gain.source, minus\n");
        HAS(text, want);
        free(text);
        qi_free(ir);
    }
}

/* The size of a stock for the pass is the power of ten above the size of
 * its start value, also for a stock below zero (ADR 0025 section 3). */
void test_gain_size_of_a_stock_below_zero(void)
{
    static const char *const starts[] = { "-2m^3", "-20m^3", "-0.5m^3", "2m^3" };
    static const char *const sizes[] = { "= 10\n", "= 100\n", "= 1\n", "= 10\n" };
    for (size_t i = 0; i < sizeof starts / sizeof *starts; i++) {
        char content[1024];
        snprintf(content, sizeof content,
                 "%%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                 "#Tank: #Phenomenon & { volume: %%volume, empties: %%time, base: %%volume / %%time, outflow: %%volume / %%time,\n"
                 "  speed: .outflow == .base + .volume / .empties,\n"
                 "  leak: #Interaction & { source: .volume, rate: .outflow, conserved: false } }\n"
                 "tank: #Tank & { volume: %s, empties: 100s, base: 1m^3/s }\n",
                 starts[i]);
        QIr *ir = compile(content);
        if (!ir) continue;
        char *text = qi_text(ir), want[128];
        snprintf(want, sizeof want, "  inner tank.leak.gain.source.1: dim[m^3]@0 %s", sizes[i]);
        HAS(text, want);
        free(text);
        qi_free(ir);
    }
}

/* --- defects that a third hunt planted, and that no test found (quad-tdz) ------------------------------- */

/* Two planted defects have no test, because no content reaches their code:
 *
 * - E3: gain_reads gives 2 for a reader with no model and an owner of a model
 *   of the same phenomenon. A phenomenon with models has no kernel of its
 *   own (the errors "a phenomenon with models has no kernel of its own" in
 *   elab.c), so that reader does not exist.
 * - E17: the owner watches its flows when it cannot make a copy. The copy
 *   needs the name of a transfer of the owner on the loop, and each transfer
 *   of native.rate has one (elab.c, the transfers of interactions with a
 *   rate). The other cause, a field with the path of the copy, is an error
 *   of the compile, so no IR comes out. */

/* A tank with a leak of volume / empties and a law `limit` of the caller. */
#define LIMITED(fields, limit, values)                                                                     \
    "%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"                                         \
    "#Tank: #Phenomenon & {\n"                                                                              \
    "    volume: %volume, empties: %time, inflow: %volume / %time, most: %volume / %time, outflow: %volume / %time\n" \
    "    " fields "\n"                                                                                      \
    "    speed: .outflow == .volume / .empties\n"                                                           \
    "    " limit "\n"                                                                                       \
    "    tap:  #Interaction & { sink: .volume, rate: .inflow, conserved: false }\n"                         \
    "    leak: #Interaction & { source: .volume, rate: .outflow, conserved: false }\n"                      \
    "}\n"                                                                                                   \
    "tank: #Tank & { volume: 0.1m^3, empties: 100s, inflow: 0.002m^3/s, most: 1m^3/s" values " }\n"

static void leak_is_watched(const char *content)
{
    QIr *ir = compile(content);
    if (!ir) return;
    const QiTransfer *leak = transfer(ir, "leak");
    CHECK(leak && leak->watched);
    qi_free(ir);
}

/* E10. A condition that tests two cells that are not constants bounds the
 * one by the other: with `||`, the outflow must be below `most` when the
 * level is below `least`. So the outflow can follow the level, and the flow
 * is watched. The pass marks each tested cell, the first one also. */
void test_gain_condition_of_two_cells(void)
{
    leak_is_watched(LIMITED("least: %time, level: %time, ok: bool", "limit: .ok == (.outflow <= .most || .level >= .least)",
                            ", least: 5s, ok: true"));
    leak_is_watched(LIMITED("least: %time, level: %time, ok: bool", "limit: .ok == (.level >= .least || .outflow <= .most)",
                            ", least: 5s, ok: true"));
}

/* E11. A condition with a field of atoms that has no value: the application
 * gives `ok`, so the condition can bound the outflow or not. The compiler
 * cannot tell what the outflow follows, and the flow is watched. With `ok:
 * true` the same condition bounds against a constant only (see
 * test_gain_bound_by_a_constant). */
void test_gain_condition_with_a_loose_field(void)
{
    leak_is_watched(LIMITED("ok: bool", "limit: .ok == (.outflow <= .most)", ""));
}

/* E29. A bound on a cell also bounds each cell from which a propagator
 * computes it. The inequality bounds `total`, and the law `sum` computes the
 * total from the outflow. The walk from the outflow does not meet the total,
 * so only the spread of the bound to the outflow makes the flow watched. */
void test_gain_bound_spreads_to_the_cells_before_it(void)
{
    leak_is_watched(LIMITED("b: %time, base: %volume / %time, total: %volume / %time",
                            "sum: .total == .outflow + .base, cap: .total <= .volume / .b", ", b: 50s, base: 0.001m^3/s"));
}

/* E16. The size of a stock is the smallest power of ten that is larger than
 * the start: 10 for 1 m^3 and 100 for 10 m^3, and not the start itself. */
void test_gain_size_of_a_power_of_ten(void)
{
    static const char *const starts[] = { "1m^3", "10m^3", "0m^3", "999m^3" };
    static const char *const sizes[] = { "= 10\n", "= 100\n", "= 1\n", "= 1000\n" };
    for (size_t i = 0; i < sizeof starts / sizeof *starts; i++) {
        char content[1024];
        snprintf(content, sizeof content,
                 "%%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                 "#Tank: #Phenomenon & { volume: %%volume, empties: %%time, outflow: %%volume / %%time,\n"
                 "  speed: .outflow == .volume / .empties,\n"
                 "  leak: #Interaction & { source: .volume, rate: .outflow, conserved: false } }\n"
                 "tank: #Tank & { volume: %s, empties: 100s }\n",
                 starts[i]);
        QIr *ir = compile(content);
        if (!ir) continue;
        char *text = qi_text(ir), want[128];
        snprintf(want, sizeof want, "  inner tank.leak.gain.source.1: dim[m^3]@0 %s", sizes[i]);
        HAS(text, want);
        free(text);
        qi_free(ir);
    }
}

/* E19. A ratio that is the number 1 changes nothing: the gain of the fuel is
 * the gain of the rate, and no propagator of the gain reads the ratio. */
void test_gain_ratio_of_one(void)
{
    QIr *ir = compile("%mass:   { dimension: \"kg\", scale: -6, conserved: true }\n"
                      "%energy: { dimension: \"J\", scale: -3, conserved: true }\n"
                      "#Burn: #Reaction & { fuel: #Interaction & { conserved: false }, heat: #Interaction & { conserved: false } }\n"
                      "#Fire: #Phenomenon & { wood: %mass, heat: %energy, life: %time, burning: %mass / %time,\n"
                      "  heating: %energy / %mass, speed: .burning == .wood / .life,\n"
                      "  burn: #Burn & { rate: .burning, fuel: { source: .wood, ratio: 1 }, heat: { sink: .heat, ratio: .heating } } }\n"
                      "fire: #Fire & { wood: 5kg, heat: 0J, life: 40min, heating: 15MJ/kg }\n");
    if (!ir) return;
    char *text = qi_text(ir);
    HAS(text, "  fire.burn.fuel.ratio: read by K0\n");
    HAS(text, "  propagator P0, in an epoch, one way: fire.burn.fuel.gain.source = fire.burn.fuel.gain.source.2 / "
              "fire.burn.fuel.gain.source.1\n");
    free(text);
    qi_free(ir);
}

/* E23. A rate follows a cell that a kernel in C writes. The compiler cannot
 * see what the kernel does, so the flow is watched, also when the cell has a
 * value at the start. */
void test_gain_cell_that_a_kernel_writes(void)
{
    static const QkSlot slots[1] = { { "shown", QK_OUT, "m^3", -9, { Q_NINF, Q_INF } } };
    QkKernel writer = *qk_conduction();
    writer.name = "test.gauge";
    writer.slots = slots;
    writer.nslots = 1;
    writer.ntransfers = 0;
    const QkKernel *list[1] = { &writer };
    QiOptions opt = { .kernels = list, .nkernels = 1 };
    const char *name = "gauge.quad";
    const char *text = "%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                       "%level: { dimension: \"m^3\", scale: -9 }\n"
                       "#Gauge: #Port & { shown: %level }\n"
                       "#Sensor: #Phenomenon & { shown: %level, evaluator: \"test.gauge\", out: #Gauge & { shown: .shown } }\n"
                       "#Tank: #Phenomenon & { volume: %volume, empties: %time, outflow: %volume / %time, sees: #Gauge,\n"
                       "  speed: .outflow == .sees.shown / .empties,\n"
                       "  leak: #Interaction & { source: .volume, rate: .outflow, conserved: false } }\n"
                       "s: #Sensor & { shown: 1m^3 }\n"
                       "tank: #Tank & { volume: 1m^3, empties: 100s, sees: s.out }\n";
    char *diag = NULL;
    QIr *ir = qi_compile(&name, &text, 1, &opt, &diag);
    CHECK(ir != NULL);
    if (!ir) fprintf(stderr, "%s", diag);
    free(diag);
    if (!ir) return;
    const QiTransfer *leak = transfer(ir, "leak");
    CHECK(leak && leak->watched);
    qi_free(ir);
}
