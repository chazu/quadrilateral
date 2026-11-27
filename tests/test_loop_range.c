#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quad/ir.h"
#include "quad/world.h"
#include "test.h"

/* A loop of stocks with a large ratio of sizes (quad-b26). The gain of a flow
 * on the stock i for the stock j has the ratio of the sizes Sj / Si in it.
 * With a ratio of 10^12 the cell of one gain held at most 9.2 × 10^6 per
 * second and the value was 10^8, so the gain had no bound. The owner then
 * gave the loop no limit, and a fast drain in another kernel had no guard. */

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
    const char *name = "range.quad";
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
    if (w) CHECK(t_steps(w, 300000));                  /* a defect that stalls the run fails at once (quad-tdz) */
    return w;
}

static int64_t ticks(const QIr *ir, double seconds)
{
    double t = seconds;
    for (int k = ir->tick_scale; k < 0; k++) t *= 10;
    return (int64_t) llround(t);
}

/* The value of a cell, as a number in the units of its kind. */
static double value(const QIr *ir, QWorld *w, const char *path)
{
    int scale = 0;
    for (uint32_t c = 0; c < ir->ncells; c++)
        if (!strcmp(ir->cells[c].path, path)) scale = ir->kinds[ir->cells[c].kind].scale;
    QInterval v = qw_get(w, path);
    return ((double) v.lo + (double) v.hi) / 2 * pow(10, scale);
}

static bool near(double got, double want, double part)
{
    bool ok = fabs(got - want) <= part * fabs(want);
    if (!ok) fprintf(stderr, "  %.9g, and the exact value is %.9g\n", got, want);
    return ok;
}

static const QiTransfer *transfer(const QIr *ir, const char *name)
{
    for (uint32_t k = 0; k < ir->nkernels; k++)
        for (uint32_t t = 0; t < ir->kernels[k].ntransfers; t++)
            if (!strcmp(ir->kernels[k].transfers[t].name, name)) return &ir->kernels[k].transfers[t];
    CHECK(!"no such transfer");
    return NULL;
}

/* A tank a, a tank b, a pipe from a to b with k = 10^-4 per second, and a
 * drain on b with a time of 0.01 s in another kernel. The scales of the
 * volume and of k are parameters, so that a tank of 10^18 m^3 fits. */
static char *pond(const char *a, const char *b, int volume, int per)
{
    static const char form[] =
        "%%volume: { dimension: \"m^3\", scale: %d, conserved: true }\n"
        "%%flow: { dimension: \"m^3 s^-1\", scale: -3 }\n"
        "%%per: { dimension: \"s^-1\", scale: %d }\n"
        "#Wet: { volume: %%volume }\n"
        "#WetPort: #Port & #Wet\n"
        "#Tank: #Phenomenon & #Wet & { side: #WetPort & { volume: .volume } }\n"
        "#Pipe: #Phenomenon & {\n"
        "    hi: #WetPort, lo: #WetPort, k: %%per\n"
        "    flow: %%flow\n"
        "    law: .flow == .k * (.hi.volume - .lo.volume)\n"
        "    move: #Interaction & { source: .hi.volume, sink: .lo.volume, rate: .flow }\n"
        "}\n"
        "#Drain: #Phenomenon & {\n"
        "    tank: #WetPort\n"
        "    empties: %%time\n"
        "    outflow: %%flow\n"
        "    speed: .outflow == .tank.volume / .empties\n"
        "    leak: #Interaction & { source: .tank.volume, rate: .outflow, conserved: false }\n"
        "}\n"
        "a: #Tank & { volume: %s }\n"
        "b: #Tank & { volume: %s }\n"
        "ab: #Pipe & { hi: a.side, lo: b.side, k: 0.0001Hz }\n"
        "d: #Drain & { tank: b.side, empties: 0.01s }\n";
    size_t n = sizeof form + strlen(a) + strlen(b) + 16;
    char *s = malloc(n);
    if (s) snprintf(s, n, form, volume, per, a, b);
    return s;
}

/* Runs the pond with stops of `every` seconds, and checks b at 70, 80 and
 * 100 s against the exact values times `factor`. The exact values are those
 * of a tank a of 10^12 m^3: b follows a at about 10^-6 a, and a falls with
 * the time constant 10^4 s. */
static void pond_holds(const QIr *ir, double every, double factor)
{
    static const double at[] = { 70, 80, 100 }, exact[] = { 993024.45, 992031.92, 990049.84 };
    QWorld *w = build(ir);
    if (!w) return;
    size_t next = 0;
    for (double t = every; t <= 100 + every / 2; t += every) {
        OK(qw_run(w, ticks(ir, t)));
        if (next < 3 && fabs(t - at[next]) < every / 2) CHECK(near(value(ir, w, "b.volume"), exact[next++] * factor, 0.001));
    }
    CHECK(next == 3);
    /* the drain needs steps of 5 ms at most: about 20000 steps for 100 s */
    CHECK(qw_boundaries(w) > 19000 && qw_boundaries(w) < 23000);
    qw_free(w);
}

/* A ratio of 10^12 of the sizes. Each gain of the pair has a scale with the
 * ratio of the sizes in it, so it holds the same digits as a gain on its own
 * stock. The kernel removes the ratio again. b swung from 885058 to 1053248
 * m^3. */
void test_loop_range_of_two_tanks(void)
{
    char *content = pond("1000000000000m^3", "1m^3", -3, -6);
    QIr *ir = content ? compile(content) : NULL;
    free(content);
    if (!ir) return;
    char *text = qi_text(ir);
    /* the sizes are 10^13 and 10 m^3: the gain on b for a has the scale -12 + 12, on a for b -12 - 12 */
    HAS(text, "  inner ab.move.gain.sink_1: dim[s^-1]@0 = any\n");
    HAS(text, "  inner ab.move.gain.source_2: dim[s^-1]@-24 = any\n");
    HAS(text, "  inner ab.move.gain.sink: dim[s^-1]@-12 = any\n");
    free(text);
    const QiTransfer *move = transfer(ir, "move"), *leak = transfer(ir, "leak");
    CHECK(move && !move->watched);
    CHECK(leak && !leak->watched);
    QWorld *w = build(ir);
    if (w) {
        /* each gain has a bound, and the gain on b for a is k S_a / S_b = 10^8 per second */
        OK(qw_run(w, 0));
        CHECK(near(value(ir, w, "ab.move.gain.sink_1"), 1e8, 1e-9));
        CHECK(near(value(ir, w, "ab.move.gain.source_2"), -1e-16, 1e-9));
        qw_free(w);
    }
    pond_holds(ir, 1, 1);
    pond_holds(ir, 10, 1);
    qi_free(ir);
}

/* Ratios of 10^15 and 10^18. The size of a stock is at most 10^18 units, so
 * the ratio 10^18 is the largest one. */
void test_loop_range_of_the_largest_ratios(void)
{
    static const struct { const char *a; int volume, per; double factor; } cases[] = {
        { "1000000000000000m^3", -3, -4, 1e3 },
        { "1000000000000000000m^3", 0, -4, 1e6 },
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        char *content = pond(cases[i].a, "1m^3", cases[i].volume, cases[i].per);
        QIr *ir = content ? compile(content) : NULL;
        free(content);
        if (!ir) continue;
        pond_holds(ir, 1, cases[i].factor);
        qi_free(ir);
    }
}

/* With a of 1.5 × 10^17 m^3 and k in 10^-5 per second, the change k S_a =
 * 10^14 m^3/s of the rate did not fit its inner value of a fixed scale, so
 * the gain on b for a had no bound. An inner value has 18 digits now (ADR
 * 0028), and the gain has a bound: k S_a / S_b = 10^13 per second. The
 * drain still has steps of 5 ms. */
void test_loop_range_gain_with_no_bound(void)
{
    char *content = pond("150000000000000000m^3", "1m^3", 0, -5);
    QIr *ir = content ? compile(content) : NULL;
    free(content);
    if (!ir) return;
    QWorld *w = build(ir);
    if (w) {
        OK(qw_run(w, 0));
        QInterval g = qw_get(w, "ab.move.gain.sink_1");
        CHECK(g.lo != Q_NINF && g.hi != Q_INF);
        CHECK(near(value(ir, w, "ab.move.gain.sink_1"), 1e13, 1e-9));
        QInterval leak = qw_get(w, "d.leak.gain.source");
        CHECK(leak.lo != Q_NINF && leak.hi != Q_INF);
        qw_free(w);
    }
    pond_holds(ir, 1, 1.5e5);
    qi_free(ir);
}

/* A ring of three stocks in one kernel, with start sizes of 1, 31623 and
 * 10^9. Each rate is at rest at the start: the inflow and the outflow of
 * each stock are equal. The gains on 0 for 2 and on 2 for 0 have the ratio
 * 10^9 of the sizes. The loop had no limit, and it took 28 steps for 100 s.
 * The largest eigenvalue is 3 per second: a limit of 1/6 s, and about 800
 * steps. The stocks stay at rest. */
void test_loop_range_of_a_ring(void)
{
    QIr *ir = compile("%coef: { dimension: \"s^-1\", scale: -3 }\n"
                      "%q: { dimension: \"m^3\", scale: -3, conserved: true }\n"
                      "#Sys: #Phenomenon & {\n"
                      "    x0: %q, x1: %q, x2: %q\n"
                      "    a0_0: %coef, a0_1: %coef, a0_2: %coef, a1_0: %coef, a1_1: %coef, a1_2: %coef\n"
                      "    a2_0: %coef, a2_1: %coef, a2_2: %coef\n"
                      "    r0: %q / %time, b0: %q / %time, o0: %q / %time\n"
                      "    r1: %q / %time, b1: %q / %time, o1: %q / %time\n"
                      "    r2: %q / %time, b2: %q / %time, o2: %q / %time\n"
                      "    law0: .r0 == .b0 + .a0_0 * .x0 + .a0_1 * .x1 + .a0_2 * .x2\n"
                      "    law1: .r1 == .b1 + .a1_0 * .x0 + .a1_1 * .x1 + .a1_2 * .x2\n"
                      "    law2: .r2 == .b2 + .a2_0 * .x0 + .a2_1 * .x1 + .a2_2 * .x2\n"
                      "    g0: #Interaction & { source: .x0, rate: .o0, conserved: false }\n"
                      "    f0: #Interaction & { sink: .x0, rate: .r0, conserved: false }\n"
                      "    g1: #Interaction & { source: .x1, rate: .o1, conserved: false }\n"
                      "    f1: #Interaction & { sink: .x1, rate: .r1, conserved: false }\n"
                      "    g2: #Interaction & { source: .x2, rate: .o2, conserved: false }\n"
                      "    f2: #Interaction & { sink: .x2, rate: .r2, conserved: false }\n"
                      "}\n"
                      "s: #Sys & { x0: 1m^3, b0: 1000000m^3/s, o0: 1001031621m^3/s, a0_0: -2Hz, a0_1: 1Hz, a0_2: 1Hz,\n"
                      "  x1: 31623m^3, b1: 1000000m^3/s, o1: 1000936755m^3/s, a1_0: 1Hz, a1_1: -2Hz, a1_2: 1Hz,\n"
                      "  x2: 1000000000m^3, b2: 1000000m^3/s, o2: -1998968376m^3/s, a2_0: 1Hz, a2_1: 1Hz, a2_2: -2Hz }\n");
    if (!ir) return;
    QWorld *w = build(ir);
    if (w) {
        OK(qw_run(w, ticks(ir, 100)));
        CHECK(near(value(ir, w, "s.x0"), 1, 1e-9));
        CHECK(near(value(ir, w, "s.x1"), 31623, 1e-9));
        CHECK(near(value(ir, w, "s.x2"), 1e9, 1e-9));
        CHECK(qw_boundaries(w) >= 600 && qw_boundaries(w) <= 2000);
        qw_free(w);
    }
    qi_free(ir);
}

/* A damped swing of two stocks with a gain of 9 × 10^6 per second (quad-sab).
 * x0' = -0.1 x0 - 1.1 × 10^-7 x1 and x1' = 9 × 10^6 x0 - 0.1 x1, with the
 * eigenvalues -0.1 ± 0.995i. The kernel cut the large gain at 4 per tick, so
 * D was 2.25 times too small, and x1 grew to -4.76 × 10^8 m^3 at 400 s. Now
 * the swing dies: x1 is within 0.02 m^3 of 0 at 400 s. Explicit steps at the
 * second limit damp the swing at about half of its true rate, so x1 is 27
 * m^3 at 200 s, where the exact value is -0.025 m^3 (ADR 0025, open
 * points). */
void test_loop_range_of_a_cut_gain(void)
{
    QIr *ir = compile("%c0_0: { dimension: \"s^-1\", scale: -1 }\n%c0_1: { dimension: \"s^-1\", scale: -8 }\n"
                      "%c1_0: { dimension: \"s^-1\", scale: 0 }\n%c1_1: { dimension: \"s^-1\", scale: -1 }\n"
                      "%r0: { dimension: \"m^3 s^-1\", scale: -6 }\n%r1: { dimension: \"m^3 s^-1\", scale: -3 }\n"
                      "%q0: { dimension: \"m^3\", scale: -6, conserved: true }\n"
                      "%q1: { dimension: \"m^3\", scale: -3, conserved: true }\n"
                      "#Sys: #Phenomenon & {\n"
                      "    x0: %q0, a0_0: %c0_0, a0_1: %c0_1, r0: %r0, b0: %r0\n"
                      "    g0: #Interaction & { source: .x0, rate: .b0, conserved: false }\n"
                      "    law0: .r0 == .b0 + .a0_0 * .x0 + .a0_1 * .x1\n"
                      "    f0: #Interaction & { sink: .x0, rate: .r0, conserved: false }\n"
                      "    x1: %q1, a1_0: %c1_0, a1_1: %c1_1, r1: %r1, b1: %r1\n"
                      "    g1: #Interaction & { source: .x1, rate: .b1, conserved: false }\n"
                      "    law1: .r1 == .b1 + .a1_0 * .x0 + .a1_1 * .x1\n"
                      "    f1: #Interaction & { sink: .x1, rate: .r1, conserved: false }\n"
                      "}\n"
                      "s: #Sys & { x0: 1m^3, b0: 1000m^3/s, a0_0: -0.1Hz, a0_1: -0.00000011Hz, x1: 9000000m^3,\n"
                      "  b1: 1000000000000m^3/s, a1_0: 9000000Hz, a1_1: -0.1Hz }\n");
    if (!ir) return;
    QWorld *w = build(ir);
    if (w) {
        for (int t = 25; t <= 400; t += 25) {
            OK(qw_run(w, ticks(ir, t)));
            if (t >= 350) CHECK(fabs(value(ir, w, "s.x1")) <= 0.1);
        }
        CHECK(fabs(value(ir, w, "s.x1")) <= 0.02);
        CHECK(qw_boundaries(w) < 6000);                            /* about 4000: 400 s in steps of 0.1 s */
        qw_free(w);
    }
    qi_free(ir);
}

/* A swing of two stocks, x0' = -z x0 - x1 and x1' = x0 - z x1, with the
 * flows of x0 in p (a tolerance of 50 %) and the flows of x1 in q (1 %). */
static QIr *two_tolerances(const char *z)
{
    char text[2048];
    snprintf(text, sizeof text,
             "%%coef: { dimension: \"s^-1\", scale: -7 }\n"
             "%%q: { dimension: \"m^3\", scale: -9, conserved: true }\n"
             "#Wet: { x: %%q }\n#WetPort: #Port & #Wet\n"
             "#Store: #Phenomenon & #Wet & { side: #WetPort & { x: .x } }\n"
             "#Flows: #Phenomenon & { me: #WetPort, other: #WetPort, am: %%coef, ao: %%coef, tol: %%ratio,\n"
             "  r: %%q / %%time, b: %%q / %%time,\n"
             "  out: #Interaction & { source: .me.x, rate: .b, conserved: false, tolerance: .tol },\n"
             "  law: .r == .b + .am * .me.x + .ao * .other.x,\n"
             "  in: #Interaction & { sink: .me.x, rate: .r, conserved: false, tolerance: .tol } }\n"
             "s0: #Store & { x: 1m^3 }\ns1: #Store & { x: 0m^3 }\n"
             "p: #Flows & { me: s0.side, other: s1.side, am: -%s, ao: -1Hz, b: 100m^3/s, tol: 50pct }\n"
             "q: #Flows & { me: s1.side, other: s0.side, am: -%s, ao: 1Hz, b: 100m^3/s, tol: 1pct }\n",
             z, z);
    return compile(text);
}

/* With no damping (z = 0) the second limit is the floor tolerance / root(D).
 * The owner p has the tolerance of q through a copy (quad-x50), so the floor
 * takes 1 %: the swing gains at most half of 1 % in size for each radian, a
 * factor e^0.5 for 100 radians. With the tolerance of the owner only, the
 * floor took 50 %, and the swing grew without a limit. */
void test_loop_range_of_two_tolerances(void)
{
    QIr *ir = two_tolerances("0Hz");
    if (!ir) return;
    char *text = qi_text(ir);
    HAS(text, "    loop 0: the tolerance p.tol\n    loop 0: the tolerance p.in.gain.sink.7\n");
    HAS(text, "p.in.gain.sink.7 = q.tol\n");
    free(text);
    QWorld *w = build(ir);
    if (w) {
        OK(qw_run(w, ticks(ir, 100)));
        const double size = hypot(value(ir, w, "s0.x"), value(ir, w, "s1.x"));
        CHECK(size >= 1 && size <= exp(0.5) * 1.01);
        CHECK(qw_boundaries(w) >= 9000 && qw_boundaries(w) <= 11000);  /* 100 s in steps of 0.01 s */
        qw_free(w);
    }
    qi_free(ir);
}

/* A damped swing with a damping ratio of 0.001, below the tolerance (z =
 * 0.001 per second). The second limit is |T| / (2 D) = 0.001 s, with no
 * floor (quad-k77): 10^5 steps for 100 s, and the swing decays. The exact
 * values at 100 s are e^-0.1 cos(100) = 0.780 and e^-0.1 sin(100) = -0.458.
 * Explicit steps at |T| / (2 D) damp a swing at about half of its true rate,
 * so the result is about 5 % above the exact values. A floor of 0.01 s gave
 * 1.284 and -0.758: the swing grew. */
void test_loop_range_of_a_damped_swing(void)
{
    QIr *ir = two_tolerances("0.001Hz");
    if (!ir) return;
    QWorld *w = build(ir);
    if (w) {
        OK(qw_run(w, ticks(ir, 100)));
        const double x0 = value(ir, w, "s0.x"), x1 = value(ir, w, "s1.x");
        CHECK(near(x0, exp(-0.1) * cos(100.0), 0.06));
        CHECK(near(x1, exp(-0.1) * sin(100.0), 0.06));
        CHECK(hypot(x0, x1) < 1);                                  /* the swing decays */
        CHECK(qw_boundaries(w) >= 100000 && qw_boundaries(w) <= 100200);
        qw_free(w);
    }
    qi_free(ir);
}

/* The scale of a gain cell from its value at the start (quad-qfe). x0' =
 * -0.001 x0 - 10^-13 x1 and x1' = 10^13 x0 - 0.001 x1, with x1 = 10^13 m^3
 * at the start. The gain on x1 for x0 is 10^13 per second, and the sizes
 * give the cell the scale -25: 10^38 quanta, so the gain had no bound, the
 * flow was watched, and 100 s took 93.8 million steps. The value at the
 * start gives the scale 5, and the floor of the second limit gives steps of
 * 0.01 s. */
void test_loop_range_of_a_gain_of_the_size(void)
{
    QIr *ir = compile("%coef: { dimension: \"s^-1\", scale: -3 }\n%r1: { dimension: \"m^3 s^-1\", scale: 0 }\n"
                      "%c1_0: { dimension: \"s^-1\", scale: 0 }\n%r0: { dimension: \"m^3 s^-1\", scale: -3 }\n"
                      "%c0_1: { dimension: \"s^-1\", scale: -15 }\n"
                      "%q0: { dimension: \"m^3\", scale: -3, conserved: true }\n%q1: { dimension: \"m^3\", scale: 0, conserved: true }\n"
                      "#Sys: #Phenomenon & {\n"
                      "    x0: %q0, a0_0: %coef, a0_1: %c0_1, r0: %r0, b0: %r0\n"
                      "    g0: #Interaction & { source: .x0, rate: .b0, conserved: false }\n"
                      "    law0: .r0 == .b0 + .a0_0 * .x0 + .a0_1 * .x1\n"
                      "    f0: #Interaction & { sink: .x0, rate: .r0, conserved: false }\n"
                      "    x1: %q1, a1_0: %c1_0, a1_1: %coef, r1: %r1, b1: %r1\n"
                      "    g1: #Interaction & { source: .x1, rate: .b1, conserved: false }\n"
                      "    law1: .r1 == .b1 + .a1_0 * .x0 + .a1_1 * .x1\n"
                      "    f1: #Interaction & { sink: .x1, rate: .r1, conserved: false }\n"
                      "}\n"
                      "s: #Sys & { x0: 1m^3, b0: 100m^3/s, a0_0: -0.001Hz, a0_1: -0.0000000000001Hz, x1: 10000000000000m^3,\n"
                      "  b1: 100m^3/s, a1_0: 10000000000000Hz, a1_1: -0.001Hz }\n");
    if (!ir) return;
    QWorld *w = build(ir);
    if (w) {
        OK(qw_run(w, 0));
        QInterval g = qw_get(w, "s.f1.gain.sink_1");
        CHECK(g.lo != Q_NINF && g.hi != Q_INF);
        const QiTransfer *f1 = transfer(ir, "f1");
        CHECK(f1 && !f1->watched);
        OK(qw_run(w, ticks(ir, 1)));
        CHECK(qw_boundaries(w) < 5000);                            /* about 1050: 1 s in steps of 0.001 s or more */
        CHECK(near(value(ir, w, "s.x1"), 1e13 * (cos(1.0) + sin(1.0)) * exp(-0.001), 0.01));   /* 1.38 × 10^13 m^3 */
        qw_free(w);
    }
    qi_free(ir);
}
