#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quad/ir.h"
#include "quad/world.h"
#include "test.h"

/* The acceptance tests of ADR 0028: an inner value of a law has 18 digits,
 * and its scale follows its value. The contents are copies of the hunt
 * inputs in tests/data/boundary (hunt5, gain). */

#define OK(x) CHECK((x) == QW_OK)
#define SEC 1000000LL

static QIr *compile(const char *text)
{
    const char *name = "float.quad";
    char *diag = NULL;
    QIr *ir = qi_compile(&name, &text, 1, NULL, &diag);
    CHECK(ir != NULL);
    if (!ir) fprintf(stderr, "%s", diag);
    free(diag);
    return ir;
}

static QWorld *build(const QIr *ir, bool group)
{
    QWorld *w = NULL;
    char *error = NULL;
    CHECK(qi_instantiate_group(ir, 1, NULL, group, &w, &error) == QW_OK);
    if (error) fprintf(stderr, "  %s\n", error);
    free(error);
    if (w) CHECK(t_steps(w, 300000));
    return w;
}

static bool point_of(QDecIv v, int64_t m, int e)
{
    const QDec want = qd_make(m, e, 0);
    return qd_cmp(v.lo, want) == 0 && qd_cmp(v.hi, want) == 0;
}

/* hunt5/sat18.quad and hunt5/sat-16.quad: a leak that saturates, to zero, with no floor */
#define SAT(scale, volume, law, most)                                                                              \
    "%volume: { dimension: \"m^3\", scale: " scale ", conserved: true }\n"                                       \
    "#Tank: #Phenomenon & {\n"                                                                                   \
    "    volume:  %volume\n"                                                                                     \
    "    k:       %time\n"                                                                                       \
    "    k2:      %volume * %time\n"                                                                             \
    "    k3:      %volume * %volume * %time\n"                                                                   \
    "    half:    %volume\n"                                                                                     \
    "    most:    %volume / %time\n"                                                                             \
    "    area:    %length * %length\n"                                                                           \
    "    level:   %length\n"                                                                                     \
    "    inflow:  %volume / %time\n"                                                                             \
    "    outflow: %volume / %time\n"                                                                             \
    "    speed: .outflow == " law "\n"                                                                           \
    "    tap:  #Interaction & { sink: .volume, rate: .inflow, conserved: false }\n"                              \
    "    leak: #Interaction & { source: .volume, rate: .outflow, conserved: false }\n"                           \
    "}\n"                                                                                                        \
    "tank: #Tank & { volume: " volume ", k: 100s, k2: 100m^3*s, k3: 100m^6*s, half: 0.001m^3, most: " most ", " \
    "area: 1m^2, inflow: 0m^3/s  }\n"

#define SAT18(volume) SAT("-18", volume, ".most * .volume / (.volume + .half)", "0.01m^3/s")
#define SAT16 SAT("-16", "1m^3", ".most * .volume / (.volume + .half)", "0.01m^3/s")
#define LIN18 SAT("-18", "1m^3", ".most * .volume / .half", "0.001m^3/s")

/* Acceptance test 1: sat18.quad at a volume of one quantum. The exact outflow
 * is 10^-17 m^3/s, which is 10 quanta of the rate cell. With 12 decimals the
 * product was 0 .. 10^-12 and the outflow 0 .. 10^-9 m^3/s. */
void test_float_one_quantum(void)
{
    QIr *ir = compile(SAT18("0.000000000000000001m^3"));
    if (!ir) return;
    char *text = qi_text(ir);
    CHECK(strstr(text, "  inner tank.speed.1: dim[m^6 s^-1], 18 digits = any\n") != NULL);
    CHECK(strstr(text, "kind dim[m^3], 18 digits: m^3, 18 digits, anonymous\n") != NULL);
    free(text);
    QWorld *w = build(ir, false);
    if (w) {
        OK(qw_run(w, 0));
        CHECK(point_of(qw_get_dec(w, "tank.speed.1"), 1, -20));        /* most × volume: exactly 10^-20 m^6/s */
        QInterval out = qw_get(w, "tank.outflow");
        CHECK(out.lo <= 10 && out.hi >= 10 && out.hi - out.lo <= 1);   /* within one quantum of 10^-17 m^3/s */
        char buf[64];
        qd_format_interval(qw_get_dec(w, "tank.speed.1"), buf, sizeof buf);
        CHECK(!strcmp(buf, "1e-20"));
    }
    qw_free(w);
    qi_free(ir);
}

/* the lowest value of the volume at the boundaries */
static void lowest(QWorld *w, void *ctx)
{
    int64_t *low = ctx;
    const int64_t v = qw_get(w, "tank.volume").lo;
    if (v < *low) *low = v;
}

/* Acceptance test 2: the three inputs that stalled the group step end at
 * exactly 0, with no floor, and no value is below 0. For one stop, and for a
 * stop each 10 s. */
void test_float_stall_inputs(void)
{
    static const char *const contents[] = { SAT18("1m^3"), SAT16, LIN18 };
    for (size_t c = 0; c < sizeof contents / sizeof *contents; c++)
        for (int every = 0; every < 2; every++) {
            QIr *ir = compile(contents[c]);
            QWorld *w = ir ? build(ir, true) : NULL;
            if (w) {
                int64_t low = INT64_MAX;
                qw_on_boundary(w, lowest, &low);
                for (int t = every ? 10 : 300; t <= 300; t += every ? 10 : 300) OK(qw_run(w, t * SEC));
                CHECK_I64(qw_get(w, "tank.volume").lo, 0);
                CHECK(low == 0);
                CHECK(qw_boundaries(w) < 5000);
            }
            qw_free(w);
            qi_free(ir);
        }
}

/* Acceptance test 4: gain/quadleak.quad runs to its balance at 10 m^3. With
 * 18 fixed decimals the product V² held at most 9.2 m^6, and the run stopped. */
void test_float_quadleak(void)
{
    static const char content[] =
        "%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
        "#Tank: #Phenomenon & {\n"
        "    volume:  %volume & >=0m^3\n"
        "    k:       %volume * %time\n"
        "    inflow:  %volume / %time\n"
        "    outflow: %volume / %time\n"
        "    speed:   .outflow == .volume * .volume / .k\n"
        "    tap:  #Interaction & { sink: .volume, rate: .inflow, conserved: false }\n"
        "    leak: #Interaction & { source: .volume, rate: .outflow, conserved: false }\n"
        "}\n"
        "tank: #Tank & { volume: 0m^3, k: 100m^3*s, inflow: 0m^3/s }\n";
    QIr *ir = compile(content);
    if (!ir) return;
    for (int group = 0; group < 2; group++) {
        QWorld *w = build(ir, group);
        if (!w) continue;
        OK(qw_run(w, 100000 * SEC));
        OK(qw_input(w, "tank.inflow", qi_point(1000000000000000LL)));    /* 1 m^3/s, in the quanta of the rate */
        OK(qw_run(w, 100500 * SEC));
        const int64_t v = qw_get(w, "tank.volume").lo;
        CHECK(llabs(v - 10000000000LL) <= 1000);                          /* 10 m^3 within 10^-6 m^3 */
        qw_free(w);
    }
    qi_free(ir);
}

/* Acceptance test 5: the product of the Planck constant and a frequency has
 * no field. It is exact, and so is the power. With 12 decimals it was 0, and
 * the power was 0 .. 10^8 W. */
void test_float_planck(void)
{
    QIr *ir = compile("%frequency: { dimension: \"Hz\", scale: 3 }\n"
                      "%count_rate: { dimension: \"Hz\", scale: 9 }\n"
                      "%power: { dimension: \"W\", scale: -6 }\n"
                      "#Lamp: #Phenomenon & {\n"
                      "    f: %frequency, photons: %count_rate, power: %power\n"
                      "    light: .power == 6.62607015e-34J*s * .f * .photons\n"
                      "}\n"
                      "lamp: #Lamp & { f: 5e14Hz, photons: 1e20Hz }\n");
    QWorld *w = ir ? build(ir, false) : NULL;
    if (w) {
        OK(qw_run(w, 0));
        CHECK(point_of(qw_get_dec(w, "lamp.light.2"), 3313035075LL, -28));   /* h × f: 3.313035075 × 10^-19 J */
        QInterval p = qw_get(w, "lamp.power");
        CHECK(p.lo == 33130350 && p.hi == 33130351);                          /* 33.13035075 W, outward in µW */
    }
    qw_free(w);
    qi_free(ir);
}

/* Acceptance test 6: gain/multi3.quad with the group step needs at most 1200
 * steps. The quotient volume / empties had 9 decimals, and the run needed
 * 17922 steps. */
void test_float_multi3(void)
{
    QIr *ir = compile("%volume: { dimension: \"m^3\", scale: -9, conserved: true }\n"
                      "#Wet: { volume: %volume }\n"
                      "#WetPort: #Port & #Wet\n"
                      "#Tank: #Phenomenon & #Wet & {\n"
                      "    inflow:  %volume / %time\n"
                      "    side: #WetPort & { volume: .volume }\n"
                      "    tap:  #Interaction & { sink: .volume, rate: .inflow, conserved: false }\n"
                      "}\n"
                      "#Drain: #Phenomenon & {\n"
                      "    tank: #WetPort\n"
                      "    empties: %time\n"
                      "    base: %volume / %time\n"
                      "    outflow: %volume / %time\n"
                      "    speed:   .outflow == .base + .tank.volume / .empties\n"
                      "    leak: #Interaction & { source: .tank.volume, rate: .outflow, conserved: false }\n"
                      "}\n"
                      "tank: #Tank & { volume: 0.1m^3, inflow: 30.006m^3/s }\n"
                      "d1: #Drain & { tank: tank.side, empties: 100s, base: 10m^3/s }\n"
                      "d2: #Drain & { tank: tank.side, empties: 100s, base: 10m^3/s }\n"
                      "d3: #Drain & { tank: tank.side, empties: 100s, base: 10m^3/s }\n");
    QWorld *w = ir ? build(ir, true) : NULL;
    if (w) {
        for (int t = 600; t <= 6000; t += 600) OK(qw_run(w, t * SEC));
        CHECK(qw_boundaries(w) <= 1200);
        CHECK(llabs(qw_get(w, "tank.volume").lo - 200000000) <= 10);         /* the balance: 0.2 m^3 */
    }
    qw_free(w);
    qi_free(ir);
}

/* Acceptance test 7, on one platform: two runs with the same inputs give the
 * same hash, and a snapshot gives the same run. A floating cell is a derived
 * cell: the hash does not cover it, the change log has no entry for it, and
 * the restore does not stage it. (test_float_world_kind: it takes no input.) */
void test_float_not_state(void)
{
    QIr *ir = compile(SAT18("1m^3"));
    if (!ir) return;
    QWorld *a = build(ir, true), *b = build(ir, true), *c = build(ir, true);
    if (a && b && c) {
        qw_log_changes(a, true);
        OK(qw_run(a, 100 * SEC));
        OK(qw_run(b, 100 * SEC));
        CHECK(qw_hash(a) == qw_hash(b));
        QnCell inner;
        OK(qw_find(a, "tank.speed.1", &inner));
        CHECK(qn_is_float(qw_net(a), inner));
        /* an input that the world refuses changes no state */
        CHECK(qw_input(a, "tank.speed.1", qi_point(1)) == QW_EOWNER);
        CHECK(qw_input(a, "tank.none", qi_point(1)) == QW_ENAME);
        CHECK(qw_switch(a, 9999, "none", NULL) == QW_ENAME);
        CHECK(qw_hash(a) == qw_hash(b));
        size_t n = 0;
        const QwChange *log = qw_changes(a, &n);
        CHECK(n > 0);
        for (size_t i = 0; i < n; i++) CHECK(log[i].cell != inner);
        void *bytes = NULL;
        size_t len = 0;
        OK(qw_snapshot(a, &bytes, &len));
        OK(qw_restore(c, bytes, len));
        free(bytes);
        CHECK(qw_hash(c) == qw_hash(a));
        OK(qw_run(a, 300 * SEC));
        OK(qw_run(b, 300 * SEC));
        OK(qw_run(c, 300 * SEC));
        CHECK(qw_hash(a) == qw_hash(b));
        CHECK(qw_hash(c) == qw_hash(a));
        CHECK(qw_get(c, "tank.volume").lo == 0);
    }
    qw_free(a);
    qw_free(b);
    qw_free(c);
    qi_free(ir);
}

/* The kind of a floating cell in the world, and what refuses it */
void test_float_world_kind(void)
{
    QWorld *w = qw_new(1, -6);
    QwKind f, f2, plain;
    QwPhen p;
    OK(qw_float_kind(w, "m^3", &f));
    OK(qw_float_kind(w, "m^3", &f2));
    CHECK(f == f2);
    OK(qw_anonymous_kind(w, "m^3", 0, &plain));
    CHECK(plain != f);
    OK(qw_phenomenon(w, "t", &p));
    QnCell c;
    CHECK(qw_cell(w, "t.a", f, qi_top(), &c) == QW_ETYPE);                  /* a cell of 18 digits is derived */
    CHECK(strstr(qw_error(w), "anonymous m^3, 18 digits") != NULL);
    CHECK(qw_derived_cell(w, "t.b", f, qi_point(0), &c) == QW_ETYPE);       /* its base is the whole range */
    OK(qw_derived_cell(w, "t.c", f, qi_top(), &c));
    CHECK(qn_is_float(qw_net(w), c));
    CHECK(qw_input(w, "t.c", qi_point(1)) == QW_EOWNER);
    qw_free(w);
}

/* --- ADR 0030: the system sets the digits of a derived field ------------------------ */

/* A floating cell with a base in the network: an epoch starts the cell at
 * its base, and the base holds. qn_get and qn_base give whole quanta of the
 * scale of the type, rounded outward. */
void test_derived_digits_network(void)
{
    QNet *net = qn_new();
    QDim joule = qdim_none(), kelvin = qdim_none(), capacity;
    joule.exp[Q_BASE_LENGTH] = 2;
    joule.exp[Q_BASE_MASS] = 1;
    joule.exp[Q_BASE_TIME] = -2;
    kelvin.exp[Q_BASE_TEMPERATURE] = 1;
    capacity = joule;
    capacity.exp[Q_BASE_TEMPERATURE] = -1;
    QType te = qtype_make(0, joule, -3), tc = qtype_make(0, capacity, -3), tt = qtype_make(0, kelvin, -6);
    QnCell e, c, t;
    CHECK(qn_cell(net, &te, qi_point(1000), &e) == QN_OK);                  /* 1 J */
    CHECK(qn_cell(net, &tc, qi_point(3000), &c) == QN_OK);                  /* 3 J/K */
    CHECK(qn_float_cell_in(net, &tt, (QInterval) { 0, Q_INF }, &t) == QN_OK);
    CHECK(qn_is_float(net, t));
    CHECK(qn_base(net, t).lo == 0 && qn_base(net, t).hi == Q_INF);
    CHECK(qn_stage(net, t, qi_point(1)) == QN_EDOMAIN);                     /* no input: the laws give the value */
    CHECK(qn_float_cell_in(net, &tt, (QInterval) { 1, 0 }, &t) == QN_EVALUE);
    CHECK(qn_product(net, e, c, t, NULL) == QN_OK);                         /* energy == capacity * temperature */
    CHECK(qn_propagate(net) == QN_OK);
    /* 1/3 K: whole quanta for a reader of the scale, and 18 digits for a law */
    CHECK(qn_get(net, t).lo == 333333 && qn_get(net, t).hi == 333334);
    QInterval fine = qd_to_fixed(qn_get_dec(net, t), -17);
    CHECK(fine.lo == 33333333333333333 && fine.hi == 33333333333333334);
    /* each epoch starts the cell at its base: another energy gives another value */
    CHECK(qn_stage(net, e, qi_point(6000)) == QN_OK);
    CHECK(qn_begin_epoch(net) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK(qn_get(net, t).lo == 2000000 && qn_get(net, t).hi == 2000000);
    /* the base holds: an energy below zero gives a temperature below the base */
    CHECK(qn_stage(net, e, qi_point(-1000)) == QN_OK);
    CHECK(qn_begin_epoch(net) == QN_OK);
    CHECK(qn_propagate(net) == QN_CONTRADICTION);
    CHECK(qn_stage(net, e, qi_point(9000)) == QN_OK);
    CHECK(qn_begin_epoch(net) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK(qn_get(net, t).lo == 3000000 && qn_get(net, t).hi == 3000000);
    qn_free(net);
}

#define GAUGE                                                                                                    \
    "%level: { dimension: \"m\", scale: -3 }\n"                                                                  \
    "%area:  { dimension: \"m^2\", scale: -3 }\n"                                                                \
    "%fill:  { dimension: \"m^3\", scale: -3 }\n"                                                                \
    "#Tank: #Phenomenon & {\n"                                                                                   \
    "    shown:  %level & >=0m @derived\n"                                                                       \
    "    twice:  %level @derived\n"                                                                              \
    "    volume: %fill\n"                                                                                        \
    "    base:   %area\n"                                                                                        \
    "    rule:   .volume == .base * .shown\n"                                                                    \
    "    double: .twice == 2 * .shown\n"                                                                         \
    "}\n"                                                                                                        \
    "t: #Tank & { volume: 1m^3, base: 3m^2 }\n"

/* A derived field in source is a cell of 18 digits with the kind of its
 * field. A law that reads it reads each digit. A reader of whole quanta
 * gets the value rounded outward to the scale of the kind. The range of its
 * types holds in each epoch. */
void test_derived_digits_field(void)
{
    QIr *ir = compile(GAUGE);
    if (!ir) return;
    const QiCell *shown = NULL;
    for (uint32_t i = 0; i < ir->ncells; i++)
        if (!strcmp(ir->cells[i].path, "t.shown")) shown = &ir->cells[i];
    CHECK(shown != NULL);
    if (shown) {
        CHECK(shown->domain == QI_FLOAT && shown->derived && !shown->inner);
        CHECK(!strcmp(ir->kinds[shown->kind].name, "%level") && !ir->kinds[shown->kind].floating);
        CHECK(ir->kinds[shown->kind].scale == -3);
        CHECK(shown->base.lo == 0 && shown->base.hi == Q_INF);
    }
    char *text = qi_text(ir);
    CHECK(strstr(text, "  derived t.shown: %level = >= 0\n") != NULL);
    CHECK(strstr(text, "  derived t.twice: %level = any\n") != NULL);
    free(text);
    QWorld *w = build(ir, false);
    if (w) {
        QnCell c;
        OK(qw_run(w, 0));
        OK(qw_find(w, "t.shown", &c));
        CHECK(qn_is_float(qw_net(w), c));
        /* 1/3 m: one or two steps of the kind for a reader of whole quanta */
        CHECK(qw_get(w, "t.shown").lo == 333 && qw_get(w, "t.shown").hi == 334);
        /* the second law reads each digit: 2/3 m is 0.666 .. 0.667, and not 0.666 .. 0.668 */
        CHECK(qw_get(w, "t.twice").lo == 666 && qw_get(w, "t.twice").hi == 667);
        QInterval fine = qd_to_fixed(qw_get_dec(w, "t.twice"), -17);
        CHECK(fine.lo == 66666666666666666 && fine.hi == 66666666666666667);
        CHECK(qw_input(w, "t.shown", qi_point(1)) == QW_EOWNER);            /* the laws give its value */
        uint64_t before = qw_hash(w);
        OK(qw_input(w, "t.volume", qi_point(6000)));
        CHECK(qw_get(w, "t.shown").lo == 2000 && qw_get(w, "t.shown").hi == 2000);
        CHECK(qw_hash(w) != before);
        /* the range of the types holds: a volume below zero contradicts `>=0m` */
        CHECK(qw_input(w, "t.volume", qi_point(-3000)) == QW_ECONTRADICTION);
    }
    qw_free(w);
    qi_free(ir);
}
