#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kernels.h"
#include "quad/ir.h"
#include "quad/world.h"
#include "test.h"

/* The acceptance tests of ADR 0029: a library law names the kernel operation
 * that computes it, and a kernel reports rates to the stepper of the host.
 * The kernel is `heat` of kernels/, and it carries its library, which is
 * kernels/heat.quad: content names no file, and refers to heat.#Conduction. */

#define OK(x) CHECK((x) == QW_OK)
#define SEC 1000000LL

#define HAS(text, part)                                                                \
    do {                                                                               \
        const char *t_ = (text), *p_ = (part);                                         \
        t_checks++;                                                                    \
        if (!t_ || !strstr(t_, p_)) {                                                  \
            t_failures++;                                                              \
            fprintf(stderr, "%s:%d:\n  got    %s\n  wanted a text with %s\n", __FILE__, __LINE__, t_ ? t_ : "(none)", p_); \
        }                                                                              \
    } while (0)

static QiOptions standard(void)
{
    QiOptions opt = { 0 };
    opt.kernels = qk_standard(&opt.nkernels);
    return opt;
}

/* Compiles the library with `rest`, with the kernels of `opt`. NULL with the diagnostics in *diag, which the
 * caller frees. */
static QIr *compile_with(const char *rest, const QiOptions *opt, char **diag)
{
    const char *names[1] = { "world.quad" }, *src[1] = { rest };
    return qi_compile(names, src, 1, opt, diag);
}

static QIr *compile(const char *rest)
{
    QiOptions opt = standard();
    char *diag = NULL;
    QIr *ir = compile_with(rest, &opt, &diag);
    CHECK(ir != NULL);
    if (!ir) fprintf(stderr, "%s", diag);
    free(diag);
    return ir;
}

static const char *compile_error(const char *rest)
{
    static char *last;
    QiOptions opt = standard();
    free(last);
    last = NULL;
    QIr *ir = compile_with(rest, &opt, &last);
    CHECK(ir == NULL);
    qi_free(ir);
    return last ? last : "";
}

static QWorld *build(const QIr *ir, const QiOptions *opt, bool group)
{
    QWorld *w = NULL;
    char *error = NULL;
    CHECK(qi_instantiate_group(ir, 1, opt, group, &w, &error) == QW_OK);
    if (error) fprintf(stderr, "  %s\n", error);
    free(error);
    if (w) CHECK(t_steps(w, 300000));
    return w;
}

#define ROOMS                                                                           \
    "#Room: heat.#HeatStore\n"                                                               \
    "#Wall: heat.#Conduction\n"                                                              \
    "living: #Room & { temperature: 303.15K, capacity: 10000J/K }\n"                    \
    "cellar: #Room & { temperature: 293.15K, capacity: 10000J/K }\n"

/* --- the network: one function for many rows ---------------------------------------- */

typedef struct { int calls; } Count;

/* out = in0 - in1, for each row */
static void difference(QNet *net, void *ctx, const QnCell *cells, size_t n)
{
    ((Count *) ctx)->calls++;
    for (size_t r = 0; r < n; r += 3)
        qn_tell_dec(net, cells[r + 2], qd_sub(qn_get_dec(net, cells[r]), qn_get_dec(net, cells[r + 1])));
}

/* A table propagator gives the values of the laws, also in an epoch in part: a row whose cells did not change
 * keeps its result, and a row with a changed cell gets a new one. */
void test_table_propagator(void)
{
    enum { ROWS = 4 };
    QNet *net = qn_new();
    QType t = qtype_make(0, qdim_none(), -3);
    QnCell in[ROWS + 1], out[ROWS], cells[ROWS * 3], twice[ROWS];
    for (int i = 0; i <= ROWS; i++) CHECK(qn_cell(net, &t, qi_point(1000 * (i * i)), &in[i]) == QN_OK);
    for (int r = 0; r < ROWS; r++) {
        CHECK(qn_cell(net, &t, qi_top(), &out[r]) == QN_OK);
        CHECK(qn_cell(net, &t, qi_top(), &twice[r]) == QN_OK);
        cells[r * 3] = in[r + 1];
        cells[r * 3 + 1] = in[r];
        cells[r * 3 + 2] = out[r];
        CHECK(qn_sum(net, twice[r], out[r], out[r], NULL) == QN_OK);       /* a law reads the result */
    }
    Count count = { 0 };
    CHECK(qn_table(net, cells, 0, 2, 1, difference, &count) == QN_EVALUE);
    CHECK(qn_table(net, cells, ROWS, 2, 1, NULL, &count) == QN_EVALUE);
    CHECK(qn_table(net, cells, ROWS, 2, 1, difference, &count) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    for (int r = 0; r < ROWS; r++) {
        CHECK_I64(qn_get(net, out[r]).lo, 1000 * (2 * r + 1));
        CHECK_I64(qn_get(net, out[r]).hi, 1000 * (2 * r + 1));
        CHECK_I64(qn_get(net, twice[r]).lo, 2000 * (2 * r + 1));
    }
    /* one cell changes: the two rows that read it get new values, and the function does not narrow the others */
    CHECK(qn_stage(net, in[2], qi_point(5000)) == QN_OK);
    CHECK(qn_begin_epoch(net) == QN_OK);
    const int before = count.calls;
    CHECK(qn_propagate(net) == QN_OK);
    CHECK(count.calls > before);
    /* (the counts below are the runs of the network: the test build QN_CHECK_EPOCH calls the function again) */
    CHECK_I64(qn_get(net, out[0]).lo, 1000);
    CHECK_I64(qn_get(net, out[1]).lo, 4000);
    CHECK_I64(qn_get(net, out[1]).hi, 4000);
    CHECK_I64(qn_get(net, out[2]).lo, 4000);
    CHECK_I64(qn_get(net, out[3]).lo, 7000);
    CHECK_I64(qn_get(net, twice[1]).lo, 8000);
    CHECK_I64(qn_get(net, twice[1]).hi, 8000);
    /* no cell changes: the function does not run */
    CHECK(qn_begin_epoch(net) == QN_OK);
    const uint64_t same = qn_runs(net);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK_I64((int64_t) qn_runs(net), (int64_t) same);
    CHECK_I64(qn_get(net, out[2]).lo, 4000);
    /* a range for a cell: a range for each row that reads it */
    CHECK(qn_stage(net, in[0], (QInterval) { 0, 500 }) == QN_OK);
    CHECK(qn_begin_epoch(net) == QN_OK);
    CHECK(qn_propagate(net) == QN_OK);
    CHECK(qn_get(net, out[0]).lo == 500 && qn_get(net, out[0]).hi == 1000);
    CHECK(qn_get(net, twice[0]).lo == 1000 && qn_get(net, twice[0]).hi == 2000);
    qn_free(net);
}

/* --- acceptance test 1: the kernel and the laws agree --------------------------------- */

/* The two rooms with library types. The kernel computes the laws of the two rooms and of the wall. A run with the
 * kernels, a run with the laws only and a run with the check end at the same state. */
void test_heat_two_rooms(void)
{
    QIr *ir = compile(ROOMS "wall: #Wall & { hot: living.side, cold: cellar.side, conductance: 10W/K }\n");
    if (!ir) return;
    CHECK_I64(ir->nops, 3);
    for (uint32_t i = 0; i < ir->nops; i++) {
        CHECK(ir->ops[i].why == NULL);
        CHECK(!strcmp(ir->ops[i].kernel, "heat"));
    }
    uint32_t covered = 0;
    for (uint32_t i = 0; i < ir->nprops; i++) covered += ir->props[i].cover != 0;
    CHECK_I64(covered, 4);                                 /* the storage of two rooms, and the two parts of the flow */
    char *text = qi_text(ir);
    HAS(text, "  propagator P2, in an epoch, with no kernel: wall.flow.1 = living.temperature - cellar.temperature\n");
    HAS(text, "  operation heat.conduction, in an epoch: computes wall.flow\n"
              "    in hot.temperature = living.temperature\n"
              "    in cold.temperature = cellar.temperature\n"
              "    in conductance = wall.conductance\n"
              "    out power = wall.power\n");
    HAS(text, "  operation heat.storage, in an epoch: computes living.storage\n"
              "    in energy = living.energy\n"
              "    in capacity = living.capacity\n"
              "    out temperature = living.temperature\n");
    free(text);
    for (int group = 0; group < 2; group++) {
        QiOptions kernels = standard(), laws = standard(), check = standard();
        laws.laws_only = true;
        check.check_operations = true;
        QWorld *a = build(ir, &kernels, group), *b = build(ir, &laws, group), *c = build(ir, &check, group);
        if (a && b && c) {
            OK(qw_run(a, 0));
            /* the power at the start: 10 W/K × 10 K */
            CHECK(qw_get(a, "wall.power").lo == 100000000000 && qw_get(a, "wall.power").hi == 100000000000);
            OK(qw_run(a, 600 * SEC));
            OK(qw_run(b, 600 * SEC));
            OK(qw_run(c, 600 * SEC));
            CHECK(qw_hash(a) == qw_hash(b));
            CHECK(qw_hash(a) == qw_hash(c));
            CHECK_I64((int64_t) qw_boundaries(a), (int64_t) qw_boundaries(b));
            CHECK(qw_get(a, "living.temperature").lo == qw_get(b, "living.temperature").lo);
            CHECK(qw_get(a, "living.temperature").lo > 299000000 && qw_get(a, "living.temperature").lo < 300000000);
            /* the kernel runs fewer propagators: the laws of the library have none */
            CHECK(qn_runs(qw_net(a)) < qn_runs(qw_net(b)));
            /* the energy of the two rooms is conserved */
            CHECK_I64(qw_get(a, "living.energy").lo + qw_get(a, "cellar.energy").lo, 3031500000LL + 2931500000LL);
        }
        qw_free(a);
        qw_free(b);
        qw_free(c);
    }
    /* a world needs the kernels of the compile */
    QWorld *w = NULL;
    char *error = NULL;
    CHECK(qi_instantiate(ir, 1, NULL, &w, &error) == QW_EKERNEL);
    HAS(error, "unknown evaluator \"heat.");
    free(error);
    qw_free(w);
    qi_free(ir);
}

/* --- acceptance test 3: a wall of an author among library walls ---------------------- */

#define OWN_WALL                                                                                       \
    "#OwnWall: #Phenomenon & {\n"                                                                      \
    "    hot:  heat.#ThermalPort\n"                                                                         \
    "    cold: heat.#ThermalPort\n"                                                                         \
    "    conductance: heat.%conductance\n"                                                                  \
    "    power: heat.%energy / %time\n"                                                                     \
    "    flow:  .power == .conductance * (.hot.temperature - .cold.temperature) * 0.5\n"               \
    "    heat:  #Interaction & { source: .hot.energy, sink: .cold.energy, rate: .power }\n"            \
    "}\n"

/* A ring of rooms with library walls and one wall of an author. The law of the author runs as propagators. It
 * reads the temperature of its two rooms, and a law has no direction: so the storage law of those two rooms runs
 * also. No other law of the library runs. The result is the result of the laws. */
void test_heat_mixed(void)
{
    char src[8192];
    size_t at = (size_t) snprintf(src, sizeof src, "%s", "#Room: heat.#HeatStore\n#Wall: heat.#Conduction\n" OWN_WALL);
    enum { N = 12 };
    for (int i = 0; i < N; i++)
        at += (size_t) snprintf(src + at, sizeof src - at, "r%d: #Room & { temperature: %dK, capacity: %dJ/K }\n", i,
                                290 + (i * 7) % 20, 10000 + (i % 5) * 1000);
    for (int i = 0; i + 1 < N; i++)
        at += (size_t) snprintf(src + at, sizeof src - at, "w%d: #Wall & { hot: r%d.side, cold: r%d.side, conductance: %dW/K }\n",
                                i, i, i + 1, 5 + i % 3);
    snprintf(src + at, sizeof src - at, "own: #OwnWall & { hot: r%d.side, cold: r0.side, conductance: 8W/K }\n", N - 1);
    QIr *ir = compile(src);
    if (!ir) return;
    CHECK_I64(ir->nops, N + N - 1);
    uint32_t out = 0;
    for (uint32_t i = 0; i < ir->nops; i++) {
        const char *name = ir->phens[ir->ops[i].phen].name;
        const bool beside = !strcmp(name, "r0") || !strcmp(name, "r11");
        CHECK((ir->ops[i].why != NULL) == beside);
        out += ir->ops[i].why != NULL;
    }
    CHECK_I64(out, 2);
    char *text = qi_text(ir);
    HAS(text, "  operation heat.storage: not in use, the laws run: the law own.flow can give r0.temperature a value, and the "
              "operation computes it\n");
    free(text);
    /* each other propagator of a law of the library has the mark, and the law of the author has none */
    for (uint32_t i = 0; i < ir->nprops; i++) {
        const QiProp *p = &ir->props[i];
        const bool beside = !strcmp(p->name, "r0.storage") || !strcmp(p->name, "r11.storage");
        const bool library_law = strstr(p->name, ".storage") || (strstr(p->name, ".flow") && strncmp(p->name, "own.", 4));
        if (library_law) CHECK((p->cover != 0) == !beside);
        if (!strncmp(p->name, "own.", 4)) CHECK(p->cover == 0);
    }
    for (int group = 0; group < 2; group++) {
        QiOptions kernels = standard(), laws = standard(), check = standard();
        laws.laws_only = true;
        check.check_operations = true;
        QWorld *a = build(ir, &kernels, group), *b = build(ir, &laws, group), *c = build(ir, &check, group);
        if (a && b && c) {
            OK(qw_run(a, 300 * SEC));
            OK(qw_run(b, 300 * SEC));
            OK(qw_run(c, 300 * SEC));
            CHECK(qw_hash(a) == qw_hash(b));
            CHECK(qw_hash(a) == qw_hash(c));
            CHECK(qn_runs(qw_net(a)) * 2 < qn_runs(qw_net(b)));
        }
        qw_free(a);
        qw_free(b);
        qw_free(c);
    }
    qi_free(ir);
}

/* --- acceptance test 4: a kernel with a defect ----------------------------------------- */

enum { W_HOT, W_COLD, W_G, W_POWER, W_NSLOTS };
static const QkSlot wrong_slots[W_NSLOTS] = {
    [W_HOT]   = { "hot.temperature",  QK_IN,  "K",   0, { Q_NINF, Q_INF } },
    [W_COLD]  = { "cold.temperature", QK_IN,  "K",   0, { Q_NINF, Q_INF } },
    [W_G]     = { "conductance",      QK_IN,  "W/K", 0, { Q_NINF, Q_INF } },
    [W_POWER] = { "power",            QK_OUT, "W",   0, { Q_NINF, Q_INF } },
};
static const char *const wrong_laws[] = { "flow" };

/* twice the power of the law */
static void wrong_conduction(const QkTable *t)
{
    const QDecIv two = qd_point(qd_make(2, 0, 0));
    for (uint32_t r = 0; r < t->n; r++)
        t->out[W_POWER][r] = qd_mul(two, qd_mul(t->in[W_G][r], qd_sub(t->in[W_HOT][r], t->in[W_COLD][r])));
}

static const QkOperation wrong_ops[] = { { "conduction", wrong_slots, W_NSLOTS, wrong_laws, 1, wrong_conduction } };
static const QkKernel wrong_heat = {
    .abi_version = QK_ABI_VERSION,
    .size = sizeof(QkKernel),
    .qr_version = QR_VERSION,
    .name = "wrong",
    .flags = QK_RATES | QK_STATELESS | QK_PORTABLE,
    .ops = wrong_ops,
    .nops = 1,
};

#define WRONG_WALL                                                                                     \
    "#Room: heat.#HeatStore\n"                                                                              \
    "#Bad: #Phenomenon & {\n"                                                                          \
    "    hot:  heat.#ThermalPort\n"                                                                         \
    "    cold: heat.#ThermalPort\n"                                                                         \
    "    conductance: heat.%conductance\n"                                                                  \
    "    power: heat.%energy / %time\n"                                                                     \
    "    flow:  .power == .conductance * (.hot.temperature - .cold.temperature)\n"                     \
    "    heat:  #Interaction & { source: .hot.energy, sink: .cold.energy, rate: .power }\n"            \
    "    evaluator: \"wrong.conduction\"\n"                                                           \
    "}\n"                                                                                              \
    "living: #Room & { temperature: 303.15K, capacity: 10000J/K }\n"                                   \
    "cellar: #Room & { temperature: 293.15K, capacity: 10000J/K }\n"                                   \
    "wall: #Bad & { hot: living.side, cold: cellar.side, conductance: 10W/K }\n"

/* The check runs each law next to its operation. A kernel with a wrong factor fails at the first read. With no
 * check, the kernel gives its wrong result: the check is the test of a kernel. */
void test_heat_check_finds_a_defect(void)
{
    const QkKernel *list[2] = { qk_heat(), &wrong_heat };
    QiOptions opt = { .kernels = list, .nkernels = 2 }, check = opt;
    check.check_operations = true;
    char *diag = NULL;
    QIr *ir = compile_with(WRONG_WALL, &opt, &diag);
    CHECK(ir != NULL);
    if (!ir) fprintf(stderr, "%s", diag);
    free(diag);
    if (!ir) return;
    QWorld *w = NULL;
    char *error = NULL;
    CHECK(qi_instantiate(ir, 1, &check, &w, &error) == QW_OK);
    free(error);
    if (w) {
        CHECK(qw_run(w, 0) == QW_EKERNEL);
        HAS(qw_error(w), "the operation wrong.conduction does not agree with the laws for 'wall.power': the laws give 100, "
                         "and the operation gives 200");
        CHECK(qw_run(w, 10 * SEC) == QW_EKERNEL);          /* the world stays failed */
    }
    qw_free(w);
    w = NULL;
    CHECK(qi_instantiate(ir, 1, &opt, &w, &error) == QW_OK);
    if (w) {
        OK(qw_run(w, 0));
        CHECK(qw_get(w, "wall.power").lo == 200000000000);
    }
    qw_free(w);
    qi_free(ir);
}

/* --- acceptance test 6: a use that the operation does not fit ---------------------------- */

/* A law has no direction, and an operation computes one. A wall with a known power and no conductance needs the
 * other direction: the laws compute the conductance, the IR gives the reason, and it is no error. */
void test_heat_other_direction(void)
{
    QIr *ir = compile(ROOMS "wall: #Wall & { hot: living.side, cold: cellar.side, power: 100W }\n");
    if (!ir) return;
    const QiOpUse *wall = NULL;
    for (uint32_t i = 0; i < ir->nops; i++)
        if (!strcmp(ir->phens[ir->ops[i].phen].name, "wall")) wall = &ir->ops[i];
    CHECK(wall != NULL);
    if (wall) HAS(wall->why, "wall.conductance has no one value in the content, and no other law gives it one: the laws can "
                             "compute it");
    for (uint32_t i = 0; i < ir->nprops; i++)
        if (!strcmp(ir->props[i].name, "wall.flow")) CHECK(ir->props[i].cover == 0);
    char *text = qi_text(ir);
    HAS(text, "  operation heat.conduction: not in use, the laws run: wall.conductance has no one value in the content, and "
              "no other law gives it one: the laws can compute it\n");
    HAS(text, "  propagator P2, in an epoch: wall.flow.1 = living.temperature - cellar.temperature\n");
    /* the law of the wall runs and reads the temperature of each room, so the law of each room runs also */
    HAS(text, "  operation heat.storage: not in use, the laws run: the law wall.flow can give living.temperature a value, and "
              "the operation computes it\n");
    free(text);
    QiOptions opt = standard();
    QWorld *w = build(ir, &opt, false);
    if (w) {
        OK(qw_run(w, 0));
        /* 100 W / 10 K */
        CHECK(qw_get(w, "wall.conductance").lo == 10000 && qw_get(w, "wall.conductance").hi == 10000);
    }
    qw_free(w);
    qi_free(ir);

    /* a conductance with a range and no one value: the laws can compute it */
    ir = compile(ROOMS "wall: #Wall & { hot: living.side, cold: cellar.side, conductance: >=5W/K & <=15W/K }\n");
    if (ir) {
        text = qi_text(ir);
        HAS(text, "  operation heat.conduction: not in use, the laws run: wall.conductance has no one value in the content, and "
                  "no other law gives it one: the laws can compute it\n");
        free(text);
    }
    qi_free(ir);

    /* a second law gives the power a value: the operation does not compute it alone */
    ir = compile(ROOMS "#Capped: heat.#Conduction & { most: heat.%energy / %time, cap: .power <= .most }\n"
                 "wall: #Capped & { hot: living.side, cold: cellar.side, conductance: 10W/K, most: 500W }\n");
    if (ir) {
        text = qi_text(ir);
        HAS(text, "  operation heat.conduction: not in use, the laws run: the law wall.cap can give wall.power a value, and the "
                  "operation computes it\n");
        free(text);
    }
    qi_free(ir);
}

/* --- the errors of a mark ------------------------------------------------------------------ */

void test_heat_mark_errors(void)
{
    /* the law is the meaning: a mark with no law is an error */
    HAS(compile_error(ROOMS "#NoLaw: #Phenomenon & { hot: heat.#ThermalPort, cold: heat.#ThermalPort, conductance: heat.%conductance,\n"
                      "  power: heat.%energy / %time, heat: #Interaction & { source: .hot.energy, sink: .cold.energy, rate: .power },\n"
                      "  evaluator: \"heat.conduction\" }\n"
                      "wall: #NoLaw & { hot: living.side, cold: cellar.side, conductance: 10W/K, power: 1W }\n"),
        "error: wall names the operation heat.conduction, which computes the law flow, and wall has no law with that name. "
        "The law is the meaning, and the operation is only faster\n");
    /* a slot with no cell */
    HAS(compile_error(ROOMS "#NoField: #Phenomenon & { hot: heat.#ThermalPort, cold: heat.#ThermalPort,\n"
                      "  power: heat.%energy / %time, flow: .power == 2W/K * (.hot.temperature - .cold.temperature),\n"
                      "  heat: #Interaction & { source: .hot.energy, sink: .cold.energy, rate: .power },\n"
                      "  evaluator: \"heat.conduction\" }\n"
                      "wall: #NoField & { hot: living.side, cold: cellar.side }\n"),
        "error: wall: the operation heat.conduction needs wall.conductance, which is not a cell\n");
    /* a port that is not connected */
    HAS(compile_error(ROOMS "wall: #Wall & { hot: living.side, conductance: 10W/K }\n"), "is not connected");
    /* a slot with another dimension */
    HAS(compile_error(ROOMS "#Odd: #Phenomenon & { hot: heat.#ThermalPort, cold: heat.#ThermalPort, conductance: heat.%capacity,\n"
                      "  power: heat.%energy, flow: .power == .conductance * (.hot.temperature - .cold.temperature),\n"
                      "  evaluator: \"heat.conduction\" }\n"
                      "wall: #Odd & { hot: living.side, cold: cellar.side, conductance: 10J/K }\n"),
        "error: wall: the operation heat.conduction needs wall.conductance in W/K, and wall.conductance is in J/K\n");
    /* an operation computes a rate, and it moves no quantity: the interaction has a rate */
    HAS(compile_error(ROOMS "#NoRate: #Phenomenon & { hot: heat.#ThermalPort, cold: heat.#ThermalPort, conductance: heat.%conductance,\n"
                      "  power: heat.%energy / %time, flow: .power == .conductance * (.hot.temperature - .cold.temperature),\n"
                      "  heat: #Interaction & { source: .hot.energy, sink: .cold.energy },\n"
                      "  evaluator: \"heat.conduction\" }\n"
                      "wall: #NoRate & { hot: living.side, cold: cellar.side, conductance: 10W/K }\n"),
        "error: wall.heat has no rate, and the operation heat.conduction of wall computes a rate and moves no quantity. Give "
        "the interaction a rate, as in `rate: .power`\n");
    /* with no kernels in the options, the front end knows no operation */
    QiOptions none = { 0 };
    char *diag = NULL;
    QIr *ir = compile_with("%heat: { dimension: \"J\", conserved: true }\n"
                           "#Store: #Phenomenon & { energy: %heat, evaluator: \"heat.storage\" }\n"
                           "store: #Store & { energy: 1J }\n", &none, &diag);
    CHECK(ir == NULL);
    HAS(diag, "unknown evaluator \"heat.");
    free(diag);
    qi_free(ir);
}

/* ADR 0029, decision 13: a kernel exports its types. The kernel carries its library, the compiler loads it
 * with the kernel, and content refers to a type with the name of the kernel. */
void test_heat_export(void)
{
    /* the kernel has its library, with its package */
    const QkKernel *heat = qk_heat();
    CHECK(heat->library != NULL);
    HAS(heat->library, "\npackage heat\n");
    HAS(heat->library, "#Conduction: #Phenomenon & {");

    /* content names no file: each test of this file compiles its own text only. The types and the kinds have
     * the name of the kernel */
    QIr *ir = compile(ROOMS "wall: #Wall & { hot: living.side, cold: cellar.side, conductance: 10W/K }\n");
    if (ir) {
        char *text = qi_text(ir);
        HAS(text, "kind heat.%energy: ");
        HAS(text, "kind heat.%temperature: K, scale -6");
        HAS(text, "operation heat.conduction, in an epoch: computes wall.flow");
        free(text);
    }
    qi_free(ir);

    /* The package of a kernel is closed. A name with no package does not find a type of the kernel, and the
     * content can have its own type with that name */
    HAS(compile_error("#Room: #HeatStore\nliving: #Room & { temperature: 300K, capacity: 10kJ/K }\n"), "#HeatStore");
    ir = compile("%warmth: { dimension: \"J\", conserved: true }\n"
                 "#HeatStore: #Phenomenon & { energy: %warmth }\n"
                 "#Conduction: #Phenomenon & { loss: %warmth / %time }\n"
                 "own: #HeatStore & { energy: 5J }\n"
                 ROOMS);
    if (ir) {
        char *text = qi_text(ir);
        HAS(text, "operation heat.storage, in an epoch: computes living.storage");
        CHECK(!strstr(text, "computes own."));
        free(text);
    }
    qi_free(ir);

    /* with no kernel, content has no library */
    QiOptions none = { 0 };
    char *diag = NULL;
    ir = compile_with(ROOMS, &none, &diag);
    CHECK(ir == NULL);
    HAS(diag, "heat.#HeatStore is not a type");
    free(diag);
    qi_free(ir);

    /* a library has the line `package NAME` with the name of its kernel */
    QkKernel other = *heat;
    other.name = "warmth";
    const QkKernel *list[1] = { &other };
    QiOptions opt = { .kernels = list, .nkernels = 1 };
    diag = NULL;
    ir = compile_with("#Tank: #Phenomenon & { level: %ratio }\ntank: #Tank & { level: 1 }\n", &opt, &diag);
    CHECK(ir == NULL);
    HAS(diag, "the library of the kernel warmth does not have the line `package warmth`");
    free(diag);
    qi_free(ir);

    /* a kernel with a table of the size before the library exports nothing */
    QkKernel old = *heat;
    old.size = QK_SIZE_V2;
    list[0] = &old;
    diag = NULL;
    ir = compile_with(ROOMS, &opt, &diag);
    CHECK(ir == NULL);
    HAS(diag, "heat.#HeatStore is not a type");
    free(diag);
    qi_free(ir);
}

/* --- the world: an operation and its cells ------------------------------------------------ */

void test_world_operation(void)
{
    QWorld *w = qw_new(1, -6);
    QwKind temp, cond, power, energy;
    QwPhen p;
    QnCell cells[4], stock;
    OK(qw_kind(w, "temperature", "K", -6, false, &temp));
    OK(qw_kind(w, "conductance", "W/K", -3, false, &cond));
    OK(qw_kind(w, "power", "W", -6, false, &power));
    OK(qw_kind(w, "energy", "J", -3, true, &energy));
    OK(qw_phenomenon(w, "wall", &p));
    OK(qw_cell(w, "wall.hot", temp, qi_point(303150000), &cells[0]));
    OK(qw_cell(w, "wall.cold", temp, qi_point(293150000), &cells[1]));
    OK(qw_cell(w, "wall.g", cond, qi_point(10000), &cells[2]));
    OK(qw_derived_cell(w, "wall.power", power, qi_top(), &cells[3]));
    OK(qw_cell(w, "wall.store", energy, qi_point(5), &stock));
    /* a kernel that reports rates belongs to the world, and not to a phenomenon */
    CHECK(qw_attach(w, p, qk_heat()) == QW_EKERNEL);
    HAS(qw_error(w), "reports rates");
    CHECK(qw_operation(w, qk_heat(), 9, cells, 1, false) == QW_EKERNEL);
    QnCell bad[4] = { cells[0], cells[1], cells[0], cells[3] };
    CHECK(qw_operation(w, qk_heat(), 0, bad, 1, false) == QW_ETYPE);       /* a temperature where the slot has W/K */
    HAS(qw_error(w), "slot 'conductance' has dimension 'W/K'");
    OK(qw_operation(w, qk_heat(), 0, cells, 0, false));                    /* no rows: nothing */
    OK(qw_operation(w, qk_heat(), 0, cells, 1, false));
    OK(qw_run(w, 0));
    CHECK(qw_get(w, "wall.power").lo == 100000000 && qw_get(w, "wall.power").hi == 100000000);
    OK(qw_input(w, "wall.cold", (QInterval) { 283150000, 293150000 }));     /* a range in, a range out */
    CHECK(qw_get(w, "wall.power").lo == 100000000 && qw_get(w, "wall.power").hi == 200000000);
    qw_free(w);
}
