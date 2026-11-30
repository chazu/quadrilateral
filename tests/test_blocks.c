#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kernels.h"
#include "quad/ir.h"
#include "quad/network.h"
#include "quad/world.h"
#include "test.h"

/* ADR 0031 section 1: a law in an `if` block holds while the condition of
 * the block is true. The network has a guard for a propagator, the compiler
 * gives each propagator of such a law the cell of the condition, and the
 * world steps content with a block as one group. */

#define OK(x) CHECK((x) == QW_OK)
#define SEC 1000000LL
#define WATT 1000000000LL     /* a power with no kind has 9 decimals */
#define MILLI 1000LL          /* the energy of the library has 3 decimals */

#define HAS(text, part)                                                                \
    do {                                                                               \
        const char *t_ = (text), *p_ = (part);                                         \
        t_checks++;                                                                    \
        if (!t_ || !strstr(t_, p_)) {                                                  \
            t_failures++;                                                              \
            fprintf(stderr, "%s:%d:\n  got    %s\n  wanted a text with %s\n", __FILE__, __LINE__, t_ ? t_ : "(none)", p_); \
        }                                                                              \
    } while (0)

/* --- the network: a propagator with a guard --------------------------------------------------- */

static QInterval iv(int64_t lo, int64_t hi) { return (QInterval) { lo, hi }; }

static QnCell num(QNet *net, QInterval base)
{
    QType t = qtype_make(0, qdim_none(), 0);
    QnCell c = 0;
    CHECK(qn_cell(net, &t, base, &c) == QN_OK);
    return c;
}

enum { B_FALSE = 1, B_TRUE = 2, B_BOTH = 3 };

void test_block_guard(void)
{
    QNet *net = qn_new();
    QnCell g = 0;
    CHECK(qn_set_cell(net, 1, 2, B_BOTH, &g) == QN_OK);
    QnCell x = num(net, iv(5, 5)), y = num(net, iv(7, 7)), z = num(net, iv(Q_NINF, Q_INF));
    QStatus why = Q_OK;

    /* a guard is a boolean cell */
    CHECK(qn_set_guard(net, x) == QN_EDOMAIN);
    CHECK(qn_set_guard(net, 9999) == QN_ECELL);

    CHECK(qn_set_guard(net, g) == QN_OK);
    CHECK(qn_sum(net, z, x, y, &why) == QN_OK);
    CHECK(qn_set_guard(net, QN_NO_GUARD) == QN_OK);

    /* an unknown guard: the propagator does nothing */
    CHECK(qn_propagate(net) == QN_OK);
    CHECK_I64(qn_get(net, z).lo, Q_NINF);
    CHECK_I64(qn_get(net, z).hi, Q_INF);

    /* a true guard: the propagator works */
    CHECK(qn_stage_set(net, g, B_TRUE) == QN_OK);
    CHECK(qn_begin_epoch(net) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK_I64(qn_get(net, z).lo, 12);
    CHECK_I64(qn_get(net, z).hi, 12);

    /* a false guard, in an epoch that starts in part: the cell that the propagator narrowed starts again */
    CHECK(qn_stage_set(net, g, B_FALSE) == QN_OK);
    CHECK(qn_begin_epoch(net) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK_I64(qn_get(net, z).lo, Q_NINF);
    CHECK_I64(qn_get(net, z).hi, Q_INF);

    /* true again, with a new value of an operand */
    CHECK(qn_stage_set(net, g, B_TRUE) == QN_OK);
    CHECK(qn_stage(net, x, iv(6, 6)) == QN_OK);
    CHECK(qn_begin_epoch(net) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK_I64(qn_get(net, z).lo, 13);

    /* ADR 0031 acceptance test 5: a change of a cell that the guard and the propagator do not read runs no
     * propagator of the block. Only the propagator of the changed cell runs */
    QnCell far = num(net, iv(1, 1)), copy = num(net, iv(Q_NINF, Q_INF));
    CHECK(qn_equal(net, copy, far, &why) == QN_OK);
    CHECK(qn_begin_epoch(net) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK(qn_stage(net, far, iv(2, 2)) == QN_OK);
    CHECK(qn_begin_epoch(net) == QN_OK);
    const uint64_t before = qn_runs(net);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK(qn_runs(net) - before <= 2);
    CHECK_I64(qn_get(net, copy).lo, 2);
    CHECK_I64(qn_get(net, z).lo, 13);

    /* the guard becomes true inside an epoch: a propagator gives it its value, and the guarded one runs */
    QnCell h = 0, t = num(net, iv(3, 3)), u = num(net, iv(Q_NINF, Q_INF));
    CHECK(qn_set_cell(net, 1, 2, B_BOTH, &h) == QN_OK);
    CHECK(qn_reify_in(net, h, t, iv(0, 10)) == QN_OK);
    CHECK(qn_set_guard(net, h) == QN_OK);
    CHECK(qn_equal(net, u, t, &why) == QN_OK);
    CHECK(qn_set_guard(net, QN_NO_GUARD) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK_I64(qn_get(net, u).lo, 3);
    /* the value leaves the range: the guard is false, and the cell has no value from the propagator */
    CHECK(qn_stage(net, t, iv(20, 20)) == QN_OK);
    CHECK(qn_begin_epoch(net) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK(qn_get_set(net, h) == B_FALSE);
    CHECK_I64(qn_get(net, u).lo, Q_NINF);
    qn_free(net);

    /* the propagator never narrows its guard: a law that cannot hold leaves the guard unknown */
    net = qn_new();
    CHECK(qn_set_cell(net, 1, 2, B_BOTH, &g) == QN_OK);
    x = num(net, iv(5, 5));
    y = num(net, iv(9, 9));
    CHECK(qn_set_guard(net, g) == QN_OK);
    CHECK(qn_equal(net, x, y, &why) == QN_OK);
    CHECK(qn_set_guard(net, QN_NO_GUARD) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK(qn_get_set(net, g) == B_BOTH);
    qn_free(net);
}

/* --- source ------------------------------------------------------------------------------------ */

static const char *library(void)
{
    static char *text;
    if (!text) {
        FILE *f = fopen("library/heat.quad", "rb");
        CHECK(f != NULL);
        if (!f) return "";
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        rewind(f);
        text = malloc((size_t) n + 1);
        text[fread(text, 1, (size_t) n, f)] = 0;
        fclose(f);
    }
    return text;
}

static QiOptions standard(void)
{
    QiOptions opt = { 0 };
    opt.kernels = qk_standard(&opt.nkernels);
    return opt;
}

static QIr *compile_diag(const char *rest, char **diag)
{
    QiOptions opt = standard();
    const char *names[2] = { "heat.quad", "world.quad" }, *src[2] = { library(), rest };
    return qi_compile(names, src, 2, &opt, diag);
}

static QIr *compile(const char *rest)
{
    char *diag = NULL;
    QIr *ir = compile_diag(rest, &diag);
    CHECK(ir != NULL);
    if (!ir) fprintf(stderr, "%s", diag);
    free(diag);
    return ir;
}

static const char *compile_error(const char *rest)
{
    static char *last;
    free(last);
    last = NULL;
    QIr *ir = compile_diag(rest, &last);
    CHECK(ir == NULL);
    qi_free(ir);
    return last ? last : "";
}

/* The world of the content, with the step method that the tool has with no option. */
static QWorld *build(const QIr *ir)
{
    QiOptions opt = standard();
    QWorld *w = NULL;
    char *error = NULL;
    CHECK(qi_instantiate(ir, 1, &opt, &w, &error) == QW_OK);
    if (error) fprintf(stderr, "  %s\n", error);
    free(error);
    if (w) CHECK(t_steps(w, 300000));
    return w;
}

/* A pot with one temperature. The laws of `blocks` give its loss. */
#define POT(blocks)                                                                     \
    "#Pot: #Phenomenon & {\n"                                                           \
    "    energy:      %energy\n"                                                        \
    "    capacity:    %capacity\n"                                                      \
    "    temperature: %temperature @derived\n"                                          \
    "    power:       %energy / %time\n"                                                \
    "    store: .energy == .capacity * .temperature\n"                                  \
    blocks                                                                              \
    "    loss: #Interaction & { source: .energy, rate: .power, conserved: false }\n"    \
    "}\n"

#define TWO_SPEEDS                                                                      \
    "    if .temperature >= 283K { fast: .power == 20W }\n"                             \
    "    if .temperature < 283K  { slow: .power == 5W }\n"

/* ADR 0031 acceptance test 1: the laws of a block hold while its condition is
 * true, and the power changes when the temperature passes the limit. */
void test_block_run(void)
{
    QIr *ir = compile(POT(TWO_SPEEDS) "pot: #Pot & { temperature: 290K, capacity: 10kJ/K }\n");
    if (!ir) return;
    CHECK(qi_has_blocks(ir));
    char *text = qi_text(ir);
    /* each propagator of the law has the cell of the condition */
    HAS(text, ", while pot.fast.");
    HAS(text, ": pot.power = pot.fast.");
    HAS(text, ", while pot.slow.");
    free(text);
    QWorld *w = build(ir);
    if (w) {
        OK(qw_run(w, 0));
        CHECK_I64(qw_get(w, "pot.power").lo, 20 * WATT);
        CHECK_I64(qw_get(w, "pot.power").hi, 20 * WATT);
        /* 7 K at 20 W need 3500 s. The rest of the time is at 5 W: 3700 s give 1.85 K */
        OK(qw_run(w, 3400 * SEC));
        CHECK_I64(qw_get(w, "pot.power").lo, 20 * WATT);
        OK(qw_run(w, 3600 * SEC));
        CHECK_I64(qw_get(w, "pot.power").lo, 5 * WATT);
        CHECK_I64(qw_get(w, "pot.power").hi, 5 * WATT);
        OK(qw_run(w, 7200 * SEC));
        /* the stops of this run cost one quantum of the energy, which is 1 mJ */
        CHECK(qw_get(w, "pot.energy").lo >= 2811500 * MILLI - 2 && qw_get(w, "pot.energy").hi <= 2811500 * MILLI);
    }
    qw_free(w);

    /* two runs have the same state */
    QWorld *a = build(ir), *b = build(ir);
    if (a && b) {
        OK(qw_run(a, 7200 * SEC));
        OK(qw_run(b, 7200 * SEC));
        CHECK(qw_hash(a) == qw_hash(b));
    }
    qw_free(a);
    qw_free(b);
    qi_free(ir);

    /* the condition can be a field with the type bool, with ! for the other case */
    ir = compile(POT("    cold: bool\n"
                     "    sense: .cold == (.temperature < 283K)\n"
                     "    if !.cold { fast: .power == 20W }\n"
                     "    if .cold  { slow: .power == 5W }\n")
                 "pot: #Pot & { temperature: 290K, capacity: 10kJ/K }\n");
    if (ir) {
        w = build(ir);
        if (w) {
            OK(qw_run(w, 7200 * SEC));
            CHECK_I64(qw_get(w, "pot.energy").lo, 2811500 * MILLI);
        }
        qw_free(w);
    }
    qi_free(ir);

    /* a block in a block: the law holds while the two conditions are true */
    ir = compile(POT("    open: *true | bool\n"
                     "    if .open {\n"
                     "        if .temperature >= 283K { fast: .power == 20W }\n"
                     "        if .temperature < 283K  { slow: .power == 5W }\n"
                     "    }\n"
                     "    if !.open { shut: .power == 0W }\n")
                 "pot: #Pot & { temperature: 290K, capacity: 10kJ/K }\n");
    if (ir) {
        w = build(ir);
        if (w) {
            OK(qw_run(w, 7200 * SEC));
            CHECK_I64(qw_get(w, "pot.energy").lo, 2811500 * MILLI);
            OK(qw_input_set(w, "pot.open", B_FALSE));
            OK(qw_run(w, 9000 * SEC));
            CHECK_I64(qw_get(w, "pot.power").hi, 0);
            CHECK_I64(qw_get(w, "pot.energy").lo, 2811500 * MILLI);
        }
        qw_free(w);
    }
    qi_free(ir);
}

/* ADR 0031 acceptance tests 2 and 3: no true block, and two true blocks. */
void test_block_cases(void)
{
    /* no block gives the rate above 300 K: the run stops, and the message names the rate */
    QIr *ir = compile(POT("    if .temperature >= 283K && .temperature < 300K { fast: .power == 20W }\n"
                          "    if .temperature < 283K { slow: .power == 5W }\n")
                      "pot: #Pot & { temperature: 310K, capacity: 10kJ/K }\n");
    if (ir) {
        QWorld *w = build(ir);
        if (w) {
            CHECK(qw_run(w, 60 * SEC) != QW_OK);
            HAS(qw_error(w), "pot.power");
        }
        qw_free(w);
    }
    qi_free(ir);

    /* two true blocks give their laws together. Laws that disagree are a contradiction: the start finds it,
     * and the message names a law and the values */
    HAS(compile_error(POT("    if .temperature >= 283K { fast: .power == 20W }\n"
                          "    if .temperature >= 280K { also: .power == 5W }\n")
                      "pot: #Pot & { temperature: 290K, capacity: 10kJ/K }\n"),
        "the values of pot at the start contradict the law pot.also: if .temperature >= 280K { .power == 5W }");

    /* two true blocks whose laws agree hold together */
    ir = compile(POT("    if .temperature >= 283K { fast: .power == 20W }\n"
                     "    if .temperature >= 280K { also: .power >= 10W }\n"
                     "    if .temperature < 283K  { slow: .power == 5W }\n")
                 "pot: #Pot & { temperature: 290K, capacity: 10kJ/K }\n");
    if (ir) {
        QWorld *w = build(ir);
        if (w) {
            OK(qw_run(w, 60 * SEC));
            CHECK_I64(qw_get(w, "pot.power").lo, 20 * WATT);
        }
        qw_free(w);
    }
    qi_free(ir);
}

/* ADR 0031 acceptance test 4, and the errors of a block. */
void test_block_source(void)
{
    /* a condition that is known when content loads: the block is a comprehension, as before */
    QIr *ir = compile("#Tank: #Phenomenon & {\n"
                      "    level: %energy\n"
                      "    if 2 > 1 { extra: %energy }\n"
                      "    if 1 > 2 { none: %energy }\n"
                      "}\n"
                      "tank: #Tank & { level: 5J, extra: 7J }\n");
    if (ir) {
        char *text = qi_text(ir);
        HAS(text, "tank.extra");
        CHECK(!strstr(text, "tank.none"));
        CHECK(!qi_has_blocks(ir));
        free(text);
    }
    qi_free(ir);

    /* a block with a condition on a field holds laws only */
    HAS(compile_error(POT("    if .temperature >= 283K { spare: %energy }\n")
                      "pot: #Pot & { temperature: 290K, capacity: 10kJ/K, power: 1W }\n"),
        "An `if` block with a condition on a field of a phenomenon holds laws only, each with a name (ADR 0031)");

    /* the condition is a truth value */
    HAS(compile_error(POT("    if .capacity { fast: .power == 20W }\n")
                      "pot: #Pot & { temperature: 290K, capacity: 10kJ/K }\n"),
        "reads pot.capacity as a truth value, and it is a quantity");

    /* the law in the block has the checks of each law */
    HAS(compile_error(POT("    if .temperature >= 283K { fast: .power == .capacity }\n")
                      "pot: #Pot & { temperature: 290K, capacity: 10kJ/K }\n"),
        "does not fit the kinds of its quantities");
}

/* A rule that switches at one limit and moves its own value back over the limit does not settle: the run
 * stops with a message (ADR 0031, open point 2). */
void test_block_no_settle(void)
{
    QIr *ir = compile("#Heater: #Phenomenon & {\n"
                      "    part:  #ThermalPort\n"
                      "    full:  %energy / %time\n"
                      "    limit: %temperature\n"
                      "    drawn: %energy / %time\n"
                      "    if .part.temperature < .limit  { on:  .drawn == .full }\n"
                      "    if .part.temperature >= .limit { off: .drawn == 0W }\n"
                      "    use: #Interaction & { sink: .part.energy, rate: .drawn, conserved: false }\n"
                      "}\n"
                      "pot:    #HeatStore & { temperature: 290K, capacity: 10kJ/K }\n"
                      "air:    #HeatStore & { temperature: 270K, capacity: 10TJ/K }\n"
                      "wall:   #Conduction & { hot: pot.side, cold: air.side, conductance: 2W/K }\n"
                      "heater: #Heater & { part: pot.side, full: 100W, limit: 283K }\n");
    if (!ir) return;
    QWorld *w = build(ir);
    if (w) {
        /* the pot cools to the limit, and the heater has no power on the way */
        OK(qw_run(w, 2000 * SEC));
        CHECK_I64(qw_get(w, "heater.drawn").hi, 0);
        CHECK(qw_run(w, 3600 * SEC) == QW_ECONDITION);
        HAS(qw_error(w), "of an `if` block changes at almost each step");
        HAS(qw_error(w), "heater.");
    }
    qw_free(w);
    qi_free(ir);
}

/* An operation of a kernel computes its law at each read (ADR 0029). A law in a block holds only for a time,
 * so the operation is not in use, and the laws run. */
void test_block_operation(void)
{
    QIr *ir = compile("#Gate: #Phenomenon & {\n"
                      "    hot:  #ThermalPort\n"
                      "    cold: #ThermalPort\n"
                      "    conductance: %conductance\n"
                      "    power: %energy / %time\n"
                      "    open:  *true | bool\n"
                      "    if .open  { flow: .power == .conductance * (.hot.temperature - .cold.temperature) }\n"
                      "    if !.open { shut: .power == 0W }\n"
                      "    heat:  #Interaction & { source: .hot.energy, sink: .cold.energy, rate: .power }\n"
                      "    evaluator: \"heat.conduction\"\n"
                      "}\n"
                      "a: #HeatStore & { temperature: 300K, capacity: 10kJ/K }\n"
                      "b: #HeatStore & { temperature: 280K, capacity: 10kJ/K }\n"
                      "gate: #Gate & { hot: a.side, cold: b.side, conductance: 5W/K }\n");
    if (!ir) return;
    char *text = qi_text(ir);
    HAS(text, "operation heat.conduction: not in use, the laws run: the law gate.flow is in an `if` block");
    free(text);
    QWorld *w = build(ir);
    if (w) {
        OK(qw_run(w, 0));
        CHECK_I64(qw_get(w, "gate.power").lo, 100 * WATT);
        OK(qw_input_set(w, "gate.open", B_FALSE));
        OK(qw_run(w, 60 * SEC));
        CHECK_I64(qw_get(w, "gate.power").hi, 0);
    }
    qw_free(w);
    qi_free(ir);
}
