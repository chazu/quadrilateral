#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "quad/ir.h"
#include "quad/network.h"
#include "quad/world.h"
#include "test.h"

/* The step of a group (ADR 0027, the prototype of branch group-step). Each test runs a world with the group on,
 * and checks the properties of the section "Acceptance tests" at each boundary: a stock with a floor is never
 * below it, nothing is lost, a balance holds, a swing does not grow, and two runs give the same state. */

#define OK(x) CHECK((x) == QW_OK)
#define SEC 1000000LL
#define VOLUME "%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"

static QIr *compile(const char *text)
{
    const char *name = "group.quad";
    char *diag = NULL;
    QIr *ir = qi_compile(&name, &text, 1, NULL, &diag);
    CHECK(ir != NULL);
    if (!ir) fprintf(stderr, "%s", diag);
    free(diag);
    return ir;
}

static QWorld *group(const QIr *ir)
{
    QWorld *w = NULL;
    char *error = NULL;
    CHECK(qi_instantiate_group(ir, 1, NULL, true, &w, &error) == QW_OK);
    if (error) fprintf(stderr, "  %s\n", error);
    free(error);
    if (w) CHECK(t_steps(w, 300000));
    return w;
}

static int64_t stock(const QWorld *w, const char *path) { return qw_get(w, path).lo; }

/* the checks at each boundary: the lowest value of up to 4 stocks, and the largest size of a swing of two */
typedef struct {
    const char *paths[4];
    int n;
    int64_t low[4];
    const char *swing[2];
    double most;          /* the largest size of the swing, in quanta */
} Watch;

static void watch(QWorld *w, void *ctx)
{
    Watch *c = ctx;
    for (int i = 0; i < c->n; i++) {
        const int64_t v = stock(w, c->paths[i]);
        if (v < c->low[i]) c->low[i] = v;
    }
    if (c->swing[0]) {
        const double a = (double) stock(w, c->swing[0]), b = (double) stock(w, c->swing[1]), s = sqrt(a * a + b * b);
        if (s > c->most) c->most = s;
    }
}

static void watch_on(QWorld *w, Watch *c)
{
    for (int i = 0; i < c->n; i++) c->low[i] = INT64_MAX;
    c->most = 0;
    qw_on_boundary(w, watch, c);
}

/* Property 1, and the limiter (ADR 0027 section 6): two pumps with constant rates empty a tank with a floor. No
 * law follows the tank, so only the limiter holds the floor. The tank stops at exactly 0, the pumps share the last
 * water by their rates, and the world reports each pump. */
void test_group_floor_and_limiter(void)
{
    QIr *ir = compile(VOLUME "#Wet: { volume: %volume }\n#WetPort: #Port & #Wet\n"
                      "#Tank: #Phenomenon & { volume: %volume & >=0m^3, side: #WetPort & { volume: .volume } }\n"
                      "#Pump: #Phenomenon & { from: #WetPort, to: #WetPort, rate: %volume / %time,\n"
                      "  move: #Interaction & { source: .from.volume, sink: .to.volume, rate: .rate } }\n"
                      "tank: #Tank & { volume: 1m^3 }\na: #Tank & { volume: 0m^3 }\nb: #Tank & { volume: 0m^3 }\n"
                      "pa: #Pump & { from: tank.side, to: a.side, rate: 0.01m^3/s }\n"
                      "pb: #Pump & { from: tank.side, to: b.side, rate: 0.03m^3/s }\n");
    if (!ir) return;
    QWorld *w = group(ir);
    if (w) {
        Watch c = { { "tank.volume" }, 1, { 0 }, { NULL, NULL }, 0 };
        watch_on(w, &c);
        OK(qw_run(w, 100 * SEC));
        CHECK(c.low[0] >= 0);
        CHECK_I64(stock(w, "tank.volume"), 0);
        CHECK(llabs(stock(w, "a.volume") - 250000000) <= 2 && llabs(stock(w, "b.volume") - 750000000) <= 2);
        uint64_t steps = 0;
        int64_t first = 0, last = 0;
        QnCell at = 0, tank = 0;
        OK(qw_find(w, "tank.volume", &tank));
        int reported = 0;
        for (size_t f = 0; f < 2; f++)
            if (qw_group_overruled(w, f, &steps, &first, &last, &at)) {
                reported++;
                CHECK(at == tank && steps >= 1 && first <= 25 * SEC);
            }
        CHECK(reported == 2);
    }
    qw_free(w);
    qi_free(ir);
}

/* The path check (ADR 0027): a leak that saturates, outflow = most × V / (V + half), with no floor in the content
 * and one long stop. The implicit step had a second root on the other side of the pole at V = -half, where the
 * laws agree, and the tank went to -2.0 m^3. Over the path to that root the rate has no bound, so the trial fails
 * and the step is shorter. The tank is never below 0 at a boundary. */
void test_group_path_check(void)
{
    static const char *const tails[2] = {
        "#Tank: #Phenomenon & { volume: %volume, half: %volume, most: %volume / %time, outflow: %volume / %time,\n"
        "  speed: .outflow == .most * .volume / (.volume + .half),\n"
        "  leak: #Interaction & { source: .volume, rate: .outflow, conserved: false } }\n"
        "tank: #Tank & { volume: 1m^3, half: 0.001m^3, most: 0.01m^3/s }\n",
        /* the same from 100 m^3 with a fast leak (hunt5/mix18.quad) */
        "#Tank: #Phenomenon & { volume: %volume, half: %volume, most: %volume / %time, outflow: %volume / %time,\n"
        "  speed: .outflow == .most * .volume / (.volume + .half),\n"
        "  leak: #Interaction & { source: .volume, rate: .outflow, conserved: false } }\n"
        "tank: #Tank & { volume: 100m^3, half: 0.1m^3, most: 10m^3/s }\n",
    };
    for (int c = 0; c < 2; c++) {
        char text[2000];
        snprintf(text, sizeof text, "%s%s", VOLUME, tails[c]);
        QIr *ir = compile(text);
        if (!ir) continue;
        QWorld *w = group(ir);
        if (w) {
            Watch wt = { { "tank.volume" }, 1, { 0 }, { NULL, NULL }, 0 };
            watch_on(w, &wt);
            OK(qw_run(w, 300 * SEC));
            CHECK(wt.low[0] >= 0);
            CHECK(stock(w, "tank.volume") >= 0 && stock(w, "tank.volume") <= 1000);
            QwGroupStats st;
            qw_group_stats(w, &st);
            CHECK(st.paths > 0);
        }
        qw_free(w);
        qi_free(ir);
    }
}

/* Properties 2 and 3: three tanks in a ring of pipes (stock/tri30000.quad). The total stays, and each tank comes
 * to 10000 m^3 */
#define RING                                                                                                       \
    "%volume: { dimension: \"m^3\", scale: -6, conserved: true }\n%per: { dimension: \"s^-1\", scale: -6 }\n"        \
    "#Wet: { volume: %volume }\n#WetPort: #Port & #Wet\n"                                                          \
    "#Tank: #Phenomenon & #Wet & { side: #WetPort & { volume: .volume } }\n"                                       \
    "#Pipe: #Phenomenon & { hi: #WetPort, lo: #WetPort, k: %per, flow: %volume / %time,\n"                         \
    "  law: .flow == .k * (.hi.volume - .lo.volume),\n"                                                            \
    "  move: #Interaction & { source: .hi.volume, sink: .lo.volume, rate: .flow } }\n"                             \
    "a: #Tank & { volume: 30000m^3 }\nb: #Tank & { volume: 0m^3 }\nc: #Tank & { volume: 0m^3 }\n"                    \
    "ab: #Pipe & { hi: a.side, lo: b.side, k: 0.1Hz }\nbc: #Pipe & { hi: b.side, lo: c.side, k: 0.1Hz }\n"         \
    "ca: #Pipe & { hi: c.side, lo: a.side, k: 0.1Hz }\n"

typedef struct { QwKind kind; int64_t total; uint64_t bad; } Books;

static void books(QWorld *w, void *ctx)
{
    Books *b = ctx;
    if (qw_total(w, b->kind) != b->total) b->bad++;
}

/* With `gains` 0 the IR has no gains, with 2 each gain is 100 times too large */
static void ring(int gains)
{
    QIr *ir = compile(RING);
    if (!ir) return;
    for (uint32_t k = 0; k < ir->nkernels; k++)
        for (uint32_t t = 0; t < ir->kernels[k].ntransfers; t++) {
            QiTransfer *tr = &ir->kernels[k].transfers[t];
            if (gains == 0) tr->uses = NULL;
            for (uint32_t m = 0; gains == 2 && tr->uses && m < 2 + tr->nmore; m++) tr->uses[m].row_size *= 100;
        }
    QWorld *w = group(ir);
    QnCell a;
    if (w && qw_find(w, "a.volume", &a) == QW_OK) {
        Books b = { qn_type(qw_net(w), a)->kind - 1, 0, 0 };
        b.total = qw_total(w, b.kind);
        qw_on_boundary(w, books, &b);
        OK(qw_run(w, 300 * SEC));
        CHECK(b.bad == 0);
        CHECK(llabs(stock(w, "a.volume") - 10000000000) <= 100 && llabs(stock(w, "b.volume") - 10000000000) <= 100);
    }
    qw_free(w);
    qi_free(ir);
}

void test_group_books_and_balance(void) { ring(1); }

/* Property 6: the same with no gains and with gains that are 100 times too large. Only the counts change */
void test_group_wrong_gains(void)
{
    ring(0);
    ring(2);
}

/* Property 4: a swing with no damping and no source (hunt4/t0-0_-1_1_0.quad): x0' = -x1, x1' = x0. The size of
 * the swing never grows above its start at a boundary */
void test_group_swing_does_not_grow(void)
{
    QIr *ir = compile("%coef: { dimension: \"s^-1\", scale: -7 }\n"
                      "%q0: { dimension: \"m^3\", scale: -9, conserved: true }\n%q1: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                      "#Sys: #Phenomenon & { x0: %q0, a0_1: %coef, r0: %q0 / %time, b0: %q0 / %time,\n"
                      "  g0: #Interaction & { source: .x0, rate: .b0, conserved: false }, law0: .r0 == .b0 + .a0_1 * .x1,\n"
                      "  f0: #Interaction & { sink: .x0, rate: .r0, conserved: false },\n"
                      "  x1: %q1, a1_0: %coef, r1: %q1 / %time, b1: %q1 / %time,\n"
                      "  g1: #Interaction & { source: .x1, rate: .b1, conserved: false }, law1: .r1 == .b1 + .a1_0 * .x0,\n"
                      "  f1: #Interaction & { sink: .x1, rate: .r1, conserved: false } }\n"
                      "s: #Sys & { x0: 1m^3, b0: 100m^3/s, a0_1: -1Hz, x1: 0m^3, b1: 100m^3/s, a1_0: 1Hz }\n");
    if (!ir) return;
    QWorld *w = group(ir);
    if (w) {
        Watch c = { { "s.x0" }, 0, { 0 }, { "s.x0", "s.x1" }, 0 };
        watch_on(w, &c);
        OK(qw_run(w, 30 * SEC));
        CHECK(c.most <= 1e9 + 100);
        /* the method damps a little: the size after about 5 turns is above 0.8 */
        const double a = (double) stock(w, "s.x0"), b = (double) stock(w, "s.x1");
        CHECK(sqrt(a * a + b * b) > 0.8e9);
    }
    qw_free(w);
    qi_free(ir);
}

/* Property 5: two runs with the same stops give the same state, and a snapshot gives the same run. The leak that
 * saturates has the state of the group in each step: the carry, the step before, and the next trial */
void test_group_same_run_and_snapshot(void)
{
    QIr *ir = compile(VOLUME "#Tank: #Phenomenon & { volume: %volume & >=0m^3, half: %volume, most: %volume / %time,\n"
                      "  outflow: %volume / %time, inflow: %volume / %time, speed: .outflow == .most * .volume / (.volume + .half),\n"
                      "  tap: #Interaction & { sink: .volume, rate: .inflow, conserved: false },\n"
                      "  leak: #Interaction & { source: .volume, rate: .outflow, conserved: false } }\n"
                      "tank: #Tank & { volume: 1m^3, half: 0.001m^3, most: 0.01m^3/s, inflow: 0.001m^3/s }\n");
    if (!ir) return;
    QWorld *one = group(ir), *two = group(ir), *three = group(ir);
    if (one && two && three) {
        for (int t = 10; t <= 50; t += 10) {
            OK(qw_run(one, t * SEC));
            OK(qw_run(two, t * SEC));
            CHECK(qw_hash(one) == qw_hash(two));
        }
        void *snap = NULL;
        size_t len = 0;
        OK(qw_snapshot(one, &snap, &len));
        OK(qw_restore(three, snap, len));
        CHECK(qw_hash(three) == qw_hash(one));
        for (int t = 60; t <= 300; t += 30) {
            OK(qw_run(one, t * SEC));
            OK(qw_run(three, t * SEC));
            CHECK(qw_hash(three) == qw_hash(one));
            CHECK_I64(stock(three, "tank.volume"), stock(one, "tank.volume"));
        }
        /* the balance: 0.01 V / (V + 0.001) = 0.001 gives 1.111 × 10^-4 m^3 */
        CHECK(llabs(stock(one, "tank.volume") - 111111) <= 1200);
        /* the hash has the state of the group: a snapshot whose last word (the change from outside) is turned
         * gives a world with the same cells and another hash */
        void *again = NULL;
        size_t n = 0;
        OK(qw_snapshot(one, &again, &n));
        QWorld *four = group(ir);
        if (four && again && n >= 8) {
            ((unsigned char *) again)[n - 8] ^= 1;
            OK(qw_restore(four, again, n));
            CHECK_I64(stock(four, "tank.volume"), stock(one, "tank.volume"));
            CHECK(qw_hash(four) != qw_hash(one));
        }
        qw_free(four);
        free(again);
        free(snap);
    }
    qw_free(one);
    qw_free(two);
    qw_free(three);
    qi_free(ir);
}

/* Property 8, inputs of the hunts: hunt5/sat18.quad with a floor in the content (18 decimals: the rate near the
 * empty tank is the rounding range [0, 10^-9] m^3/s). It ends at exactly 0 with at most 20000 steps. */
void test_group_eighteen_decimals(void)
{
    QIr *ir = compile("%volume: { dimension: \"m^3\", scale: -18, conserved: true }\n"
                      "#Tank: #Phenomenon & { volume: %volume & >=0m^3, half: %volume, most: %volume / %time,\n"
                      "  outflow: %volume / %time, speed: .outflow == .most * .volume / (.volume + .half),\n"
                      "  leak: #Interaction & { source: .volume, rate: .outflow, conserved: false } }\n"
                      "tank: #Tank & { volume: 1m^3, half: 0.001m^3, most: 0.01m^3/s }\n");
    if (!ir) return;
    QWorld *w = group(ir);
    if (w) {
        Watch c = { { "tank.volume" }, 1, { 0 }, { NULL, NULL }, 0 };
        watch_on(w, &c);
        OK(qw_run(w, 300 * SEC));
        CHECK(c.low[0] >= 0);
        CHECK_I64(stock(w, "tank.volume"), 0);
        CHECK(qw_boundaries(w) <= 20000);
    }
    qw_free(w);
    qi_free(ir);
}

/* A stock behind a port of the active model has a cell for each model. The group of the prototype has one cell
 * for each stock, so the world refuses such a flow with a message */
void test_group_port_of_the_active_model(void)
{
    QIr *ir = compile(VOLUME "#WetPort: #Port & { volume: %volume }\n"
                      "#Small: #Model & { volume: %volume, side: #WetPort & { volume: .volume } }\n"
                      "#Big: #Model & { volume: %volume, side: #WetPort & { volume: .volume } }\n"
                      "#Pond: #Phenomenon & { side: #WetPort, model: *\"small\" | text, small: #Small, big: #Big }\n"
                      "#Drain: #Phenomenon & { tank: #WetPort, empties: %time, outflow: %volume / %time,\n"
                      "  speed: .outflow == .tank.volume / .empties,\n"
                      "  leak: #Interaction & { source: .tank.volume, rate: .outflow, conserved: false } }\n"
                      "pond: #Pond & { small: { volume: 1m^3 } }\ndrain: #Drain & { tank: pond.side, empties: 100s }\n");
    if (!ir) return;
    QWorld *w = NULL;
    char *error = NULL;
    CHECK(qi_instantiate_group(ir, 1, NULL, true, &w, &error) != QW_OK && w == NULL);
    CHECK(error && strstr(error, "port of the active model"));
    free(error);
    qi_free(ir);
}

/* Property 7: random content. Two to four tanks with a floor, pipes with gains from 0.001 to 100 per second
 * between neighbours, a tap and leaks that bend. No tank is below its floor at a boundary, and nothing is lost but
 * what the tap and the leaks move. */
void test_group_random_content(void)
{
    uint64_t seed = 7;
    for (int run = 0; run < 6; run++) {
        const int n = (int) t_range(&seed, 2, 4);
        char text[8000];
        size_t at = (size_t) snprintf(text, sizeof text,
                                      "%s%%per: { dimension: \"s^-1\", scale: -9 }\n#Wet: { volume: %%volume }\n#WetPort: #Port & #Wet\n"
                                      "#Tank: #Phenomenon & #Wet & { side: #WetPort & { volume: .volume } }\n"
                                      "#Floor: #Phenomenon & { volume: %%volume & >=0m^3, side: #WetPort & { volume: .volume } }\n"
                                      "#Pipe: #Phenomenon & { hi: #WetPort, lo: #WetPort, k: %%per, flow: %%volume / %%time,\n"
                                      "  law: .flow == .k * (.hi.volume - .lo.volume),\n"
                                      "  move: #Interaction & { source: .hi.volume, sink: .lo.volume, rate: .flow } }\n"
                                      "#Leak: #Phenomenon & { tank: #WetPort, most: %%volume / %%time, half: %%volume, outflow: %%volume / %%time,\n"
                                      "  speed: .outflow == .most * .tank.volume / (.tank.volume + .half),\n"
                                      "  leak: #Interaction & { source: .tank.volume, rate: .outflow, conserved: false } }\n"
                                      "#Tap: #Phenomenon & { tank: #WetPort, rate: %%volume / %%time,\n"
                                      "  give: #Interaction & { sink: .tank.volume, rate: .rate, conserved: false } }\n", VOLUME);
        for (int i = 0; i < n; i++)
            at += (size_t) snprintf(text + at, sizeof text - at, "t%d: #Floor & { volume: %lldm^3 }\n", i, (long long) t_range(&seed, 0, 10));
        for (int i = 0; i + 1 < n; i++) {
            static const char *const ks[5] = { "0.001Hz", "0.03Hz", "1Hz", "20Hz", "100Hz" };
            at += (size_t) snprintf(text + at, sizeof text - at, "p%d: #Pipe & { hi: t%d.side, lo: t%d.side, k: %s }\n", i, i, i + 1,
                                    ks[t_range(&seed, 0, 4)]);
        }
        at += (size_t) snprintf(text + at, sizeof text - at, "l0: #Leak & { tank: t%d.side, most: %lldm^3/s, half: 0.01m^3 }\n", n - 1,
                                (long long) t_range(&seed, 1, 5));
        snprintf(text + at, sizeof text - at, "tap: #Tap & { tank: t0.side, rate: 0.1m^3/s }\n");
        QIr *ir = compile(text);
        if (!ir) continue;
        QWorld *w = group(ir);
        if (w) {
            Watch c = { { "t0.volume", "t1.volume", n > 2 ? "t2.volume" : "t1.volume", n > 3 ? "t3.volume" : "t1.volume" }, 4,
                        { 0 }, { NULL, NULL }, 0 };
            QnCell cell;
            QwKind kind = 0;
            if (qw_find(w, "t0.volume", &cell) == QW_OK) kind = qn_type(qw_net(w), cell)->kind - 1;
            const int64_t start = qw_total(w, kind);
            watch_on(w, &c);
            for (int t = 50; t <= 200; t += 50) OK(qw_run(w, t * SEC));
            for (int i = 0; i < 4; i++) CHECK(c.low[i] >= 0);
            /* the books: the start, plus the tap, minus the leak (flows of the group, in their order) */
            int64_t moved = 0;
            const int64_t now = qw_total(w, kind);
            for (uint32_t k = 0, f = 0; k < ir->nkernels; k++)
                for (uint32_t t = 0; t < ir->kernels[k].ntransfers; t++, f++) {
                    const QiTransfer *tr = &ir->kernels[k].transfers[t];
                    if (tr->from == QI_NONE) moved += qw_group_moved(w, f);
                    if (tr->to == QI_NONE) moved -= qw_group_moved(w, f);
                }
            CHECK_I64(now, start + moved);
        }
        qw_free(w);
        qi_free(ir);
    }
}

/* Property 3 and the accuracy rule: a linear tank, outflow = V / 100 s, from 1 m^3. With a tolerance of 1 % the
 * volume at 100 s is within 1 % of e^-1 (0.4 % on 2026-11-27) */
void test_group_accuracy(void)
{
    QIr *ir = compile(VOLUME "#Tank: #Phenomenon & { volume: %volume, empties: %time, outflow: %volume / %time,\n"
                      "  inflow: %volume / %time, speed: .outflow == .volume / .empties,\n"
                      "  tap: #Interaction & { sink: .volume, rate: .inflow, conserved: false },\n"
                      "  leak: #Interaction & { source: .volume, rate: .outflow, conserved: false } }\n"
                      "tank: #Tank & { volume: 1m^3, empties: 100s, inflow: 0m^3/s }\n");
    if (!ir) return;
    QWorld *w = group(ir);
    if (w) {
        OK(qw_run(w, 100 * SEC));
        const double v = (double) stock(w, "tank.volume") * 1e-9, exact = exp(-1.0);
        CHECK(fabs(v - exact) <= 0.01 * exact);
        /* a tap of 0.05 m^3/s from 100 s: the step before says nothing now, and the first step after the input is
         * short again. At 110 s: 5 + (V(100) - 5) e^-0.1, within 1 % of the change (0.4 % on 2026-11-27) */
        int64_t unit = 1;                                    /* 0.05 m^3/s in quanta of the cell of the tap */
        for (uint32_t c = 0; c < ir->ncells; c++)
            if (!strcmp(ir->cells[c].path, "tank.inflow"))
                for (int k = ir->kinds[ir->cells[c].kind].scale; k < 0; k++) unit *= 10;
        OK(qw_input(w, "tank.inflow", qi_point(unit / 20)));
        OK(qw_run(w, 110 * SEC));
        const double want = 5 + (v - 5) * exp(-0.1), got = (double) stock(w, "tank.volume") * 1e-9;
        CHECK(fabs(got - want) <= 0.01 * (want - v));
    }
    qw_free(w);
    qi_free(ir);
}

/* ADR 0027, the width of a range: the compiler marks a flow whose rate (and ratio) are functions of stocks,
 * constants and fields with one value, by laws with a direction. The width of the range of such a flow is the
 * rounding of its inner values. A field with a range or an inequality on the way: no mark */
static bool exact_of(const QIr *ir, const char *name)
{
    for (uint32_t k = 0; k < ir->nkernels; k++)
        for (uint32_t t = 0; t < ir->kernels[k].ntransfers; t++) {
            const QiTransfer *tr = &ir->kernels[k].transfers[t];
            if (tr->rate != QI_NONE && tr->stated && !strcmp(tr->stated, name)) return tr->exact;
        }
    CHECK(!"no such flow");
    return false;
}

void test_group_exact_mark(void)
{
    static const struct { const char *content, *flow; bool exact; } cases[] = {
        /* a linear leak */
        { "#Tank: #Phenomenon & { volume: %volume, empties: %time, outflow: %volume / %time,\n"
          "  speed: .outflow == .volume / .empties, leak: #Interaction & { source: .volume, rate: .outflow, conserved: false } }\n"
          "tank: #Tank & { volume: 1m^3, empties: 100s }\n", "tank.leak", true },
        /* the same with a field that has a range */
        { "#Tank: #Phenomenon & { volume: %volume, empties: %time, outflow: %volume / %time,\n"
          "  speed: .outflow == .volume / .empties, leak: #Interaction & { source: .volume, rate: .outflow, conserved: false } }\n"
          "tank: #Tank & { volume: 1m^3, empties: >=50s & <=150s }\n", "tank.leak", false },
        /* a rate between two inequalities */
        { "#Tank: #Phenomenon & { volume: %volume, empties: %time, outflow: %volume / %time, z: %volume / %time,\n"
          "  lo: .outflow >= .z, hi: .outflow <= .volume / .empties,\n"
          "  leak: #Interaction & { source: .volume, rate: .outflow, conserved: false } }\n"
          "tank: #Tank & { volume: 1m^3, empties: 100s, z: 0m^3/s }\n", "tank.leak", false },
        /* a reaction with a ratio that follows a stock */
        { "#Burn: #Reaction & { fuel: #Interaction & { conserved: false } }\n"
          "#Stove: #Phenomenon & { wood: %volume, half: %volume, c: %volume / %time, part: %ratio,\n"
          "  share: .part == .wood / (.wood + .half), burn: #Burn & { rate: .c, fuel: { source: .wood, ratio: .part } } }\n"
          "stove: #Stove & { wood: 1m^3, half: 0.001m^3, c: 0.01m^3/s }\n", "stove.burn.fuel", true },
        /* a flow of a model, with the law in its model */
        { "#TankPort: #Port & { volume: %volume }\n"
          "#Tank: #Phenomenon & { volume: %volume, side: #TankPort & { volume: .volume } }\n"
          "#Sat: #Model & { tank: #TankPort, half: %length*%length*%length, most: %volume / %time, outflow: %volume / %time,\n"
          "  speed: .outflow == .most * .tank.volume / (.tank.volume + .half),\n"
          "  leak: #Interaction & { source: .tank.volume, rate: .outflow, conserved: false } }\n"
          "#Drain: #Phenomenon & { tank: #TankPort, model: *\"slow\" | text, slow: #Sat & { tank: .tank }, fast: #Sat & { tank: .tank } }\n"
          "tank: #Tank & { volume: 1m^3 }\n"
          "d: #Drain & { tank: tank.side, slow: { half: 0.001m^3, most: 0.01m^3/s }, fast: { half: 0.001m^3, most: 0.02m^3/s } }\n",
          "d.slow.leak", true },
    };
    for (size_t c = 0; c < sizeof cases / sizeof *cases; c++) {
        char text[3000];
        snprintf(text, sizeof text, "%s%s", VOLUME, cases[c].content);
        QIr *ir = compile(text);
        if (!ir) continue;
        CHECK(exact_of(ir, cases[c].flow) == cases[c].exact);
        qi_free(ir);
    }
}

/* ADR 0027, the width of a range: noise/dose.quad. The leak and the tap are exact by their laws, so a trial allows
 * half of the width of their ranges. The balance is 0.001 m^3.
 *
 * With the limits of ADR 0018 the inner value volume / empties had a quantum of 10^-9 m^3/s, which is 1000 quanta of
 * the basin for each second. The run then rested at the balance after 362 steps, and left the exact curve early.
 * The inner value has 18 digits now (ADR 0028), so the step follows the curve to its last quantum: about 1270 steps,
 * as ADR 0028 measured with finer limits (1160), and the end is the balance to the quantum. */
void test_group_rounding_width(void)
{
    QIr *ir = compile("%volume: { dimension: \"m^3\", scale: -12, conserved: true }\n"
                      "#Basin: #Phenomenon & { volume: %volume, empties: %time, base: %volume / %time,\n"
                      "  inflow: %volume / %time, outflow: %volume / %time, speed: .outflow == .base + .volume / .empties,\n"
                      "  tap:  #Interaction & { sink: .volume, rate: .inflow, conserved: false },\n"
                      "  leak: #Interaction & { source: .volume, rate: .outflow, conserved: false } }\n"
                      "basin: #Basin & { volume: 0.0005m^3, empties: 1000s, base: 0.001m^3/s, inflow: 0.001001m^3/s }\n");
    if (!ir) return;
    CHECK(exact_of(ir, "basin.leak") && exact_of(ir, "basin.tap"));
    QWorld *w = group(ir);
    if (w) {
        for (int t = 4000; t <= 40000; t += 4000) OK(qw_run(w, t * SEC));
        CHECK(llabs(stock(w, "basin.volume") - 1000000000) <= 1);          /* 0.001 m^3: at 40000 s the curve is there */
        CHECK(qw_boundaries(w) <= 1400);
    }
    qw_free(w);
    qi_free(ir);
}
