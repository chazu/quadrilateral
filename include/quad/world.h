#ifndef QUAD_WORLD_H
#define QUAD_WORLD_H

/* A world: the host of ADR 0009 and the scheduler of ADR 0006.
 *
 * A world has quantity kinds, phenomena, cells, and kernels. A cell has a
 * path such as "roomA.energy", and the first component of the path names the
 * phenomenon that owns the cell. A cell of a conserved kind is a stock: only
 * transfers change it, and its value is always exact.
 *
 * A kernel's slot "x.y" binds to the cell "<phenomenon>.x.y", unless a port
 * connection redirects it: after qw_connect(w, wall, "hot", "roomA"), the slot
 * "hot.temperature" binds to "roomA.temperature".
 *
 * This is the C-level host. Quadrilateral source will describe the same
 * things, and error messages already name cells by path (ADR 0007).
 *
 * A phenomenon can have models (ADR 0010). A model's cells have paths under
 * the model, "roomB.fine.c0.energy", and one model is active. qw_port maps a
 * port of the phenomenon to a path prefix for each model, so that another
 * phenomenon can connect to "roomB.west" and reach the active model's cells.
 * qw_switch changes the active model with a map kernel.
 *
 * A phenomenon can be an instance (ADR 0013): it is declared dormant, it
 * starts and ends at a boundary, and its name is its key, for example
 * "combustion(building7)". An existence condition starts and ends it inside
 * qw_run, or qw_start and qw_end do, as inputs from outside.
 *
 * The scheduler is the first version of ADR 0006: every evolving kernel
 * advances to one shared boundary. A phenomenon runs at most two kernels:
 * its own, and its active model's. Each group of ADR 0009 section 9 has one
 * member.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "quad/kernel.h"
#include "quad/network.h"

typedef struct QWorld QWorld;
typedef uint32_t QwKind;
typedef uint32_t QwPhen;

typedef enum {
    QW_OK = 0,
    QW_ENAME,           /* an unknown or malformed name */
    QW_EDUP,            /* a name that already exists */
    QW_ETYPE,           /* quantity types or dimensions do not fit */
    QW_EOWNER,          /* a write to a cell that another phenomenon owns */
    QW_EKERNEL,         /* a bad contract, or a kernel broke a rule of the interface */
    QW_EINAPPLICABLE,   /* an input is outside a kernel's valid range */
    QW_ECONTRADICTION,  /* propagation found an empty domain */
    QW_ESTOCK,          /* a stock changed other than by a transfer */
    QW_ETIME,           /* a time before now, or past the end of the clock */
    QW_ELIFE,           /* an instance in the wrong state, or existence conditions that do not settle */
    QW_ESNAPSHOT,       /* bytes that are not a snapshot, or a snapshot of a world with another structure */
    QW_ECONDITION,      /* two transitions of one phenomenon have a true condition at one boundary */
    QW_ENOMEM,
} QwStatus;

const char *qw_status_str(QwStatus s);
const char *qw_error(const QWorld *w);   /* the message of the last error */

QWorld *qw_new(uint64_t seed, int8_t tick_scale);
void    qw_free(QWorld *w);
QNet   *qw_net(QWorld *w);
const QNet *qw_network(const QWorld *w);
uint64_t qw_storage_generation(const QWorld *w);

/* --- building ---------------------------------------------------------------- */

QwStatus qw_base_dim(QWorld *w, const char *name);
QwStatus qw_kind(QWorld *w, const char *name, const char *dim, int scale, bool conserved, QwKind *out);
QwStatus qw_kind_type(const QWorld *w, QwKind kind, QType *out);
/* An enumeration kind (ADR 0012): 1 to 64 atom names, in order. Atom i is
 * bit i of a set cell's mask. */
QwStatus qw_enum_kind(QWorld *w, const char *name, const char *const *atoms, unsigned n, QwKind *out);
int      qw_atom(const QWorld *w, QwKind kind, const char *name);   /* the atom's index, or -1 */
QwStatus qw_phenomenon(QWorld *w, const char *name, QwPhen *out);
QwStatus qw_find_phenomenon(const QWorld *w, const char *name, QwPhen *out);   /* QW_ENAME if there is none */
QwStatus qw_cell(QWorld *w, const char *path, QwKind kind, QInterval base, QnCell *out);
/* A set cell of an enumeration kind, with the mask of its possible atoms */
QwStatus qw_set_cell(QWorld *w, const char *path, QwKind kind, uint64_t base, QnCell *out);
/* An anonymous kind: a dimension and a scale, with no name (ADR 0001). A
 * value of an anonymous kind converts to every kind of its dimension. A
 * field with a dimension and no kind has one, and so does the value of an
 * inner expression of a law (ADR 0018). The same dimension and scale give the
 * same kind. An anonymous kind is not conserved. */
QwStatus qw_anonymous_kind(QWorld *w, const char *dim, int scale, QwKind *out);
/* An anonymous kind of 18 digits: the kind of a floating cell (ADR 0028), an
 * inner value of a law whose scale follows its value. The same dimension
 * gives the same kind. Its name is "anonymous <dimension>, 18 digits". A cell
 * of this kind is derived, with the whole range as its base, and no kernel
 * slot or flow of a group reads it. */
QwStatus qw_float_kind(QWorld *w, const char *dim, QwKind *out);
/* A derived cell: a value that the laws give. It is a derived field, such
 * as the temperature of a room whose state is its energy (ADR 0019), or an
 * inner value of a law, such as the difference in g * (a - b), or a constant
 * of a law (ADR 0018). Its base holds at every time: the whole range, a
 * bound, or a point for a constant. A derived cell is not state: qw_hash
 * does not cover it, it takes no input, and a kernel cannot write it. */
QwStatus qw_derived_cell(QWorld *w, const char *path, QwKind kind, QInterval base, QnCell *out);
/* A derived cell of 18 digits for a derived field (ADR 0030): a law that reads it reads each digit. `base` is the
 * range of its types, in quanta of the kind. qw_get, a kernel slot and each other reader of whole quanta get the
 * value rounded outward to the scale of the kind. */
QwStatus qw_float_cell(QWorld *w, const char *path, QwKind kind, QInterval base, QnCell *out);
/* A derived set cell: a truth value that the laws give, such as the
 * condition of a transition (ADR 0022 section 3). */
QwStatus qw_derived_set_cell(QWorld *w, const char *path, QwKind kind, uint64_t base, QnCell *out);
/* A second path for the cell `cell`, in the same phenomenon. A port that is a
 * view of the phenomenon's own state uses it: after
 * qw_alias(w, "roomA.west.energy", "roomA.energy"), a connection to
 * "roomA.west" reaches the room's cells. An alias is a name, not state:
 * qw_hash does not cover it, and qw_cell_path gives the cell's first path. */
QwStatus qw_alias(QWorld *w, const char *path, const char *cell);
/* The cell at a path or at an alias */
QwStatus qw_find(const QWorld *w, const char *path, QnCell *out);
const char *qw_cell_path(const QWorld *w, QnCell c);
QwStatus qw_connect(QWorld *w, QwPhen p, const char *port, const char *target);
QwStatus qw_attach(QWorld *w, QwPhen p, const QkKernel *k);
/* Gives a generated kernel to the world: qw_free calls free_kernel(k). The
 * world does not attach it: call qw_attach also. */
QwStatus qw_adopt_kernel(QWorld *w, QkKernel *k, void (*free_kernel)(QkKernel *));

/* --- models (ADR 0010) ----------------------------------------------------------- */

/* Declares a model. The first model of a phenomenon is active. A stock of an
 * inactive model must start at zero. */
QwStatus qw_model(QWorld *w, QwPhen p, const char *model);
/* Propagators added between begin and end belong to the model, and run only
 * while it is active. */
QwStatus qw_model_begin(QWorld *w, QwPhen p, const char *model);
void     qw_model_end(QWorld *w);
/* A model's kernel. Its slot "x" binds to "<p>.<model>.x" if that cell
 * exists, and otherwise to "<p>.x". */
QwStatus qw_model_attach(QWorld *w, QwPhen p, const char *model, const QkKernel *k);
/* In `model`, the port "<p>.<port>" leads to the path prefix `target`. */
QwStatus qw_port(QWorld *w, QwPhen p, const char *port, const char *model, const char *target);
/* Switches to `model` at the current time. The map kernel's slots "from.x"
 * and "to.x" bind to the old and the new model. Every stock of the old model
 * must be exactly zero afterwards, or the switch fails and nothing changes. */
QwStatus qw_switch(QWorld *w, QwPhen p, const char *model, const QkKernel *map);
const char *qw_active_model(const QWorld *w, QwPhen p);   /* NULL without models */

/* A transition (ADR 0021 section 5): a name for the way from the model
 * `from` to the model `to`, with the map kernel of the switch. A phenomenon
 * has at most one transition for each pair of models, and a name once. The
 * kernel must live as long as the world. */
QwStatus qw_transition(QWorld *w, QwPhen p, const char *name, const char *from, const char *to, const QkKernel *map);
/* Switches to `model` with the map of the transition from the active model.
 * QW_ENAME if the phenomenon has no such transition. */
QwStatus qw_switch_to(QWorld *w, QwPhen p, const char *model);

/* --- transition conditions (ADR 0022) -------------------------------------------------- */

/* A condition is a statement about one cell of the phenomenon: the value of
 * the cell is in a set. `path` is relative to the phenomenon, and it can go
 * through the port of the active model: "visible", "west.temperature". For an
 * interval cell the set is `range`, in quanta of the cell, and `mask` is 0.
 * For a set cell the set is the atoms of `mask`.
 *
 * A condition is true if each possible value of the cell is in the set, and
 * false if no possible value is. If not, it is unknown, and an unknown
 * condition changes nothing. A NULL path is the condition "never". */
typedef struct {
    const char *path;
    QInterval   range;
    uint64_t    mask;
} QwCondition;

QwCondition qw_when_true(const char *path);                  /* a boolean cell is true */
QwCondition qw_when_false(const char *path);
QwCondition qw_when_atoms(const char *path, uint64_t mask);
QwCondition qw_when_in(const char *path, QInterval range);
QwCondition qw_never(void);

/* The exact type of a phenomenon in source, such as "#DetailRoom". */
QwStatus    qw_set_type(QWorld *w, QwPhen p, const char *type);
const char *qw_type(const QWorld *w, QwPhen p);              /* "" if the phenomenon has none */

/* The condition of a transition from the content: a part of the build. The
 * world reads the conditions at the start of qw_run and after each boundary,
 * after the step for the instances. It decides each switch from the values at
 * that time, and then makes the switches in the order of the names of the
 * phenomena. Only the transitions from the active model count, and a
 * phenomenon makes one switch at most at a boundary. Two transitions of one
 * phenomenon that are true together stop the run: QW_ECONDITION. */
QwStatus qw_transition_when(QWorld *w, QwPhen p, const char *transition, const QwCondition *cond);

/* The application can replace a condition for one instance, or for each
 * instance of an exact type. The world uses the condition of the instance. If
 * there is none, it uses the condition of the exact type, and then the
 * condition from the content. A call takes effect at the current time. The
 * conditions of the application are state: qw_hash and a snapshot have them.
 * A clear of a condition that is not there is QW_ENAME. */
QwStatus qw_override_condition(QWorld *w, QwPhen p, const char *transition, const QwCondition *cond);
QwStatus qw_clear_condition(QWorld *w, QwPhen p, const char *transition);
QwStatus qw_override_type_condition(QWorld *w, const char *type, const char *transition, const QwCondition *cond);
QwStatus qw_clear_type_condition(QWorld *w, const char *type, const char *transition);

/* The condition that is in effect for a transition, and where it comes from.
 * QW_LEVEL_NONE: the transition has no condition, and only the application
 * starts its switch. The path of *out is valid until the next change of a
 * condition. */
typedef enum { QW_LEVEL_NONE, QW_LEVEL_SOURCE, QW_LEVEL_TYPE, QW_LEVEL_INSTANCE } QwLevel;
QwStatus qw_condition(const QWorld *w, QwPhen p, const char *transition, QwCondition *out, QwLevel *level);

/* --- the record of the calls of the application (ADR 0022 section 5) --------------------- */

/* The world can record each call that changes it: a run to a time, an
 * input, a start or an end of an instance, a switch, and a change of a
 * condition. A call that fails is not in the record. qw_replay makes the
 * calls again in a new world with the same structure. That world then has
 * the same state hash at each time, and each switch at the same boundary. A
 * run to a time is in the record because each stop of a run is a boundary.
 *
 * A switch with qw_switch replays through the transition between the two
 * models, so the world must have one. */
typedef enum {
    QW_CALL_RUN,
    QW_CALL_INPUT,
    QW_CALL_INPUT_SET,
    QW_CALL_START,
    QW_CALL_END,
    QW_CALL_SWITCH,
    QW_CALL_CONDITION,
    QW_CALL_TYPE_CONDITION,
} QwCallKind;

typedef struct {
    QwCallKind  kind;
    int64_t     time;        /* the time of the world at the call. QW_CALL_RUN: the time that the run went to */
    const char *target;      /* the path of a cell, the name of a phenomenon, or a type. NULL for a run */
    const char *name;        /* QW_CALL_SWITCH: the model. A condition: the transition */
    QInterval   value;       /* QW_CALL_INPUT */
    uint64_t    mask;        /* QW_CALL_INPUT_SET */
    bool        clear;       /* a condition: the call removed it */
    QwCondition cond;        /* a condition: the one that the call gave */
} QwCall;

/* Turns the record on or off. It is off by default. Turning it off keeps the entries. */
void          qw_record(QWorld *w, bool on);
/* The entries, and their number in *n. Valid until the next call that the world records. */
const QwCall *qw_calls(const QWorld *w, size_t *n);
/* Makes each call of a record, in order. A call that is not a run must have the time of the world. */
QwStatus      qw_replay(QWorld *w, const QwCall *calls, size_t n);

/* Execute the complete list or keep *current unchanged. Pass a separate,
 * fresh world from the same constructor with the same seed. The call owns
 * that scratch world, even on failure. Success replaces and frees the old
 * world, preserves its logs, and calls its boundary observer once on the
 * newly published world. Reacquire borrowed pointers after success.
 * failed receives the failing index, or n for a failure outside the list.
 * This API requires a single writer at a settled boundary. */
QwStatus qw_batch(QWorld **current, QWorld *scratch, const QwCall *calls, size_t n, size_t *failed);

/* --- instances (ADR 0013) ---------------------------------------------------------- */

/* The built-in enumeration kind "boolean": atom 0 is "false", atom 1 "true". */
QwKind qw_boolean(const QWorld *w);

/* Declares an instance: a phenomenon that starts and ends during a run. Its
 * key is its name. A name can contain letters, digits, '_', '(', ')' and ','.
 * A new instance is dormant. The call also creates the cell "<key>.alive", a
 * boolean that only the host writes; the feature name "alive" is reserved.
 *
 * The building functions above add the instance's cells, ports, models and
 * kernels, at any boundary: before the run or between calls to qw_run. A
 * stock of an instance must be declared as zero. While the instance is
 * dormant, its kernels do not run and do not exist. A phenomenon that is not
 * an instance cannot connect a port to an instance. */
QwStatus qw_instance(QWorld *w, const char *key, QwPhen *out);
/* Propagators added between begin and end belong to the instance, and run
 * only while it is alive. qw_model_begin and qw_model_end work inside. */
QwStatus qw_build_begin(QWorld *w, QwPhen p);
void     qw_build_end(QWorld *w);
/* The map kernels of the start and of the end; each can be NULL. A map's
 * slot "x" binds to "<key>.x", or through a port of the instance to a
 * participant. The start map can move stocks from the participants into the
 * instance. The end map must move every stock out: if a stock of the
 * instance is not exactly zero afterwards, the end fails and nothing
 * changes. */
QwStatus qw_instance_maps(QWorld *w, QwPhen p, const QkKernel *start, const QkKernel *end);
/* The existence condition: the path of a boolean cell. At each boundary of
 * qw_run, and when qw_run begins, the instance starts if the condition is
 * true and every participant is alive, and it ends if the condition is
 * false. An unknown condition changes nothing. When an instance ends, the
 * alive instances that connect to it end first. Starts and ends repeat until
 * nothing changes; an instance that would change twice at one boundary is
 * the error QW_ELIFE. */
QwStatus qw_exists_when(QWorld *w, QwPhen p, const char *condition);
/* Inputs from outside the simulation: start or end an instance that has no
 * condition, at the current time. A start fails while a participant is
 * dormant. An end fails while an alive instance connects to this one. At an
 * end, every cell of the instance that is not a stock returns to its
 * declared value. */
QwStatus qw_start(QWorld *w, QwPhen p);
QwStatus qw_end(QWorld *w, QwPhen p);
bool     qw_alive(const QWorld *w, QwPhen p);   /* true for a phenomenon that is not an instance */
uint64_t qw_lifetime(const QWorld *w, QwPhen p); /* zero unless a live instance */
uint64_t qw_starts(const QWorld *w);
uint64_t qw_ends(const QWorld *w);

/* --- running ------------------------------------------------------------------- */

/* Advances the world to `until`, boundary by boundary. Existence conditions
 * are checked when the call begins and after each boundary. */
QwStatus qw_run(QWorld *w, int64_t until);

/* An input from outside the simulation: replaces a value at the current time,
 * in a new epoch. A stock cannot take an input. */
QwStatus qw_input(QWorld *w, const char *path, QInterval v);
QwStatus qw_input_set(QWorld *w, const char *path, uint64_t mask);

/* A tentative prediction belongs to its issuing boundary and lineage.
 * Read it only after settlement. Preview never advances the clock. */
typedef struct {
    QwPhen producer;
    unsigned attachment; /* 0 base, 1 active model */
    uint64_t lineage, revision;
    int64_t issued;
    QkPrediction window;
    size_t assumptions;
} QwForecast;
typedef struct {
    QnCell cell;
    uint32_t slot;
    QInterval range; /* a set mask in lo for an enumeration */
    bool explicit_range;
} QwAssumption;

QwStatus qw_preview(QWorld *w, QwPhen producer, bool renew);
QwStatus qw_forecast(const QWorld *w, QwPhen producer, QwForecast *out);
bool qw_forecast_valid(const QWorld *w, const QwForecast *forecast);
QwStatus qw_assumption(const QWorld *w, const QwForecast *forecast, size_t index, QwAssumption *out);
int64_t   qw_now(const QWorld *w);
uint64_t  qw_lineage(const QWorld *w); /* local delivery identity, changes after restore */
uint64_t  qw_boundaries(const QWorld *w);
/* through ports; the top interval if unknown. A floating cell: rounded outward to whole units */
QInterval qw_get(const QWorld *w, const char *path);
/* As 18-digit intervals. A fixed bound that needs 19 digits rounds outward. */
QDecIv    qw_get_dec(const QWorld *w, const char *path);
uint64_t  qw_get_set(const QWorld *w, const char *path); /* through ports; 0 if not a set cell */
uint64_t  qw_predicts(const QWorld *w, QwPhen p);        /* predict calls so far */
uint64_t  qw_advances(const QWorld *w);                  /* advance calls so far */
uint64_t  qw_switches(const QWorld *w);
int64_t   qw_total(const QWorld *w, QwKind kind);        /* the sum of every cell of a kind */

/* --- an operation of a kernel that reports rates (ADR 0029) ------------------------ */

/* A kernel with the flag QK_RATES belongs to the world, and to no one
 * phenomenon. `op` is the index of one of its operations. `cells` has
 * `nrows` rows of the cells of the slots of the operation, in the order of
 * the slots: one row for each thing that the operation computes. The world
 * calls the operation with all rows at each read of the laws, inside
 * propagation: also at a trial state and over the path of a step of a group.
 * The operation gives each cell of a slot with the role QK_OUT its value, as
 * a law does. A cell has the dimension of its slot. The world computes each
 * row at each read: a row is for a thing that lives for the whole run, and
 * not for an instance or for a model that can be inactive.
 *
 * With `check`, the operation gives no cell a value. The world compares what
 * it computes with the value that the laws give. If the two ranges have no
 * common value, the run fails with QW_EKERNEL. */
/* Observed operations keep their source constraints. The last settlement
 * reports the strongest discrepancy across all checked output rows. */
typedef enum { QW_EQUAL_RANGE, QW_EQUAL_PROJECTION, QW_CHANGED_PROJECTION, QW_MISSES_VALUES } QwAgreement;
typedef struct { size_t checked; QwAgreement worst; } QwAudit;
QwAudit qw_observation_audit(const QWorld *w);

QwStatus qw_operation(QWorld *w, const QkKernel *k, uint32_t op, const QnCell *cells, size_t nrows, bool check);

/* --- the step of a group (ADR 0009 section 9, a prototype) ----------------------- */

/* With a group, the world steps a set of flows as one system: the host finds
 * a step with trials of the laws at the state at the end of the step, and it
 * moves the flows (see src/group.h). Kernels in C still predict and advance,
 * and the world stops each one at the end of the step of the group.
 *
 * A flow moves the stock `from` to the stock `to` (one of them can be
 * QW_NO_CELL) at the rate of the cell `rate`, times the ratio of the cell
 * `ratio` for a flow of a reaction (or QW_NO_CELL). `tolerance` is the cell
 * of its tolerance, a part of one. A flow of a model moves only while that
 * model of the phenomenon `phen` is active. A flow of an instance moves only
 * while the instance is alive.
 *
 * A gain is the change of the flow `flow` for a change of the stock
 * `column` by its size: the cell `cell` times row_size / column_size is the
 * change of the flow in units of the stock of the flow for each second, for
 * one unit of `column`. A gain that is missing costs steps, and no result:
 * the laws decide each step. */
#define QW_NO_CELL UINT32_MAX
typedef struct {
    QnCell      from, to, rate, ratio, tolerance;
    QwPhen      phen;
    const char *model;     /* NULL: the flow is not in a model */
    bool        exact;     /* the rate (and the ratio) are exact by their laws: the width of their range is rounding,
                              and a trial allows half of it (ADR 0027) */
} QwFlow;
typedef struct {
    uint32_t flow;
    QnCell   column, cell;
    int64_t  row_size, column_size;
} QwFlowGain;

/* A floor of a stock of the group: the stock never goes below `floor` quanta. The field of the stock states it,
 * as `volume: %volume & >=0m^3` (ADR 0027 section 6). */
typedef struct {
    QnCell  stock;
    int64_t floor;
} QwFloor;

/* Makes the group of the world, once, before the first run. The world copies the arrays. */
QwStatus qw_group(QWorld *w, const QwFlow *flows, size_t nflows, const QwFlowGain *gains, size_t ngains, const QwFloor *floors,
                  size_t nfloors);

/* Counts of the group, for a report. The fails count trials that did not hold, by their reason */
typedef struct {
    uint64_t steps, trials, plain, reads, probes, paths, trial_epochs;
    uint64_t fail_read;       /* the laws at a trial state: a contradiction, or a rate with no bound */
    uint64_t fail_solve;      /* the matrix of the step is singular */
    uint64_t fail_agree;      /* the laws do not agree with the trial, and a probe did not confirm a gain */
    uint64_t fail_rounds;     /* no state held in the rounds of a trial */
    uint64_t fail_accuracy;   /* a trial held, and the net flow changed by more than the tolerance */
    uint64_t fail_path;       /* a rate or a ratio has no bound over the path of the step */
    uint64_t one_tick;        /* no trial held at one tick */
    uint64_t limited;         /* steps in which the limiter overruled a law */
    uint64_t at_limit;        /* steps as long as the limit of the world: a stop, or the horizon of a kernel in C */
} QwGroupStats;
void qw_group_stats(const QWorld *w, QwGroupStats *out);

/* The report of a law that the limiter overruled (ADR 0027 section 6): the count of the steps in which the
 * limiter made the flow smaller, the start of the first and of the last such step, and the stock with the floor.
 * False if the limiter never overruled the flow. */
bool qw_group_overruled(const QWorld *w, size_t flow, uint64_t *steps, int64_t *first, int64_t *last, QnCell *stock);
uint64_t qw_trials(const QWorld *w);                   /* the epochs of the trials of the group so far */
int64_t  qw_group_moved(const QWorld *w, size_t flow); /* what the flow moved so far, in quanta of its stock */

/* For tests and tools: `fn` runs after each boundary, when the world has
 * settled. NULL turns it off. */
void qw_on_boundary(QWorld *w, void (*fn)(QWorld *w, void *ctx), void *ctx);

/* A hash of all authoritative state: the clock, the epoch, each active
 * model, and every cell's base with its path. It does not depend on the
 * order in which phenomena, models and cells were declared (ADR 0013). Two runs with
 * the same inputs must give the same hash (ADR 0004). */
uint64_t qw_hash(const QWorld *w);

/* --- snapshot and restore (ADR 0004 rule 8) ---------------------------------------- */

/* A snapshot is the state of a world at a boundary, as bytes: the clock, the
 * epoch, the base of each cell, the active model of each phenomenon, the
 * instances that are alive, and for each kernel its prediction, its
 * assumptions, its event count and its private state. A prediction decides
 * the next boundary, so it is state. It also has each condition that the
 * application gave (ADR 0022).
 *
 * qw_snapshot gives the bytes, and the caller frees them. A kernel that is
 * not stateless must give `save`, or the snapshot fails.
 *
 * qw_restore puts a snapshot back. The world must have the structure of the
 * world of the snapshot: the same phenomena, cells, models and kernels,
 * built in the same order. It can be the same world later in its run, or a
 * new world from the same build code or the same IR. After a restore, a run
 * gives the same state hash at each time as the run of the first world. The
 * change log is empty after a restore. If a restore fails, the world can be
 * in a state between the two: restore it again, or free it. */
QwStatus qw_snapshot(QWorld *w, void **bytes, size_t *len);
QwStatus qw_restore(QWorld *w, const void *bytes, size_t len);

/* --- the change log (ADR 0011 section 6) ------------------------------------------ */

/* The world commits authoritative changes at a boundary of qw_run, at a
 * successful qw_switch, at qw_input, and at the start or the end of an
 * instance. When logging is on, each commit
 * records one entry for each cell whose base changed.
 *
 * `epoch` is the epoch in which the change takes effect: the epoch number
 * after the commit. `before` and `after` are copies of the cell's base. The
 * log does not interpret them, because a cell can have another domain in the
 * same storage. For a stock, `amount` is the net transfer that the commit
 * applied, so after = before + amount. For a replaced value, `amount` is 0.
 *
 * Entries are in order of epoch, then of cell index. A failed step or a
 * failed switch records nothing. A commit records its entries even if
 * propagation in the new epoch then finds a contradiction, because the bases
 * changed. A write of the value that the cell already has records nothing. */
typedef enum { QW_CHANGE_VALUE, QW_CHANGE_STOCK } QwChangeKind;

typedef struct {
    uint64_t     epoch;
    QnCell       cell;
    QwChangeKind kind;
    QInterval    before, after;
    int64_t      amount;
} QwChange;

/* Turns logging on or off. Logging is off by default. Turning it off keeps
 * the entries that the log already has. */
void qw_log_changes(QWorld *w, bool on);
/* The entries of the log, and their number in *n. The pointer is valid until
 * the next call that commits changes or discards entries. */
const QwChange *qw_changes(const QWorld *w, size_t *n);
/* Drops every entry whose epoch is before `before_epoch`. */
void qw_changes_discard(QWorld *w, uint64_t before_epoch);

#endif
