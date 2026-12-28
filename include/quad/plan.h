#ifndef QUAD_PLAN_H
#define QUAD_PLAN_H

#include "quad/observe.h"

/* The exact finite evaluator. Bit positions follow declaration names
 * in lexical order within each role. A bit in a state set names a whole
 * tuple. The program owns all descriptors and strings. */
enum { QP_WORKERS = 16, QP_REGISTERS = 6, QP_COMMANDS = 3, QP_SENSORS = 3, QP_FIELDS = 6,
       QP_STATES = 1 << QP_REGISTERS, QP_INPUTS = 1 << QP_COMMANDS,
       QP_LANES = 1 << 20, QP_HISTORY = 4096 };
typedef struct {
    const char *name, *source;
    uint32_t cell;
} QiSignal;
typedef struct {
    QiSignal before;
    uint32_t after;
    uint8_t initial;          /* allowed truth mask */
} QiRegister;

/* A finite value is the least uniform number of complete packets.
 * Persistent means a repeatable ambiguity. Unknown means no proof. */
#define QP_PERSISTENT UINT32_MAX
#define QP_UNKNOWN (UINT32_MAX - 1)
typedef struct {
    uint32_t command_state, command_answer, evidence_state, evidence_answer;
    uint32_t predictive, exact_set, fields[1 << QP_FIELDS];
    unsigned beliefs, classes;
    bool conditional;
    const struct QpAutomaton *observer;
    const struct QpWitness *witness;
} QpRecovery;

typedef struct {
    unsigned registers, commands, parents;
    uint32_t depth;
    uint8_t classes[QP_REGISTERS]; /* distinct messages by consumer */
    uint8_t representative[QP_REGISTERS][QP_STATES];
} QiPart;
typedef struct {
    const char *joint_reason;
    unsigned count, retained;
    unsigned uses[QP_FIELDS];       /* old registers affecting a field */
    unsigned depends[QP_REGISTERS], drives[QP_REGISTERS];
    QiPart parts[QP_REGISTERS];
} QiComposition;

typedef struct QiRelation {
    uint32_t lanes, history, edits, proof_budget;
    unsigned registers, commands, readings, outputs;
    QiRegister reg[QP_REGISTERS];
    QiSignal command[QP_COMMANDS], reading[QP_SENSORS];
    uint32_t field[QP_FIELDS]; /* indices into observations */
    uint64_t prior, legal;          /* declared prior and feasible current states */
    uint64_t next[QP_STATES][QP_INPUTS];
    uint8_t value[QP_STATES], sensor[QP_STATES];
    uint64_t rows, search_nodes;
    bool total, deterministic, independent_lanes;
    QpRecovery recovery;
    const QiComposition *composition;
    const struct QiAuthority *authority;
    const struct QiFidelity *fidelity;
    const QiRelations *relations;
} QiRelation;

/* Unknown bits must have zero payload. A missing reading, a supplied
 * zero and a derived answer are distinct. Overrides replace a packet. */
typedef struct { uint8_t value, known; } QpBits;
typedef struct { QpBits command, reading; } QpEvidence;
typedef struct { uint32_t count; const QpEvidence *events; } QpWord;
typedef struct QpWitness {
    QpWord left, right, common, probe;
    bool repeat; /* the common word returns to the same unordered pair */
} QpWitness;
typedef struct { uint32_t lane; QpEvidence data; } QpOverride;
typedef struct {
    int64_t time;              /* successor time, strictly increasing */
    QpEvidence base;
    uint32_t count;
    const QpOverride *overrides; /* unique lanes in ascending order */
} QpInput;
typedef struct {
    uint64_t step;
    int64_t before, after;
    uint32_t lane;
    QpEvidence data;
} QpEvent;
typedef struct QpHistory QpHistory;

/* Filter complete rows before projecting. Unknown bits range over all
 * allowed values. Answers retain the original observation bit positions. */
typedef struct {
    uint64_t before, after, commands, answers;
    uint32_t count;                  /* distinct state-command-successor triples */
} QpProjection;
/* For two values in the sender's original bit positions, return an
 * assignment to all other registers and a command that separates them. */
bool qp_distinguish(const QiRelation *r, unsigned sender, unsigned consumer,
                    unsigned left, unsigned right, unsigned *context, unsigned *command);
/* Explain source dependencies and admission. The caller frees the text.
 * Runtime prices and choices appear on each QpFrame. */
char *qp_explain(const QIr *ir, unsigned fields);
unsigned qp_required(const QiRelation *r, unsigned fields);
uint64_t qp_universe(const QiRelation *law);
uint64_t qp_answers(const QiRelation *law, uint64_t states, unsigned fields);
QwStatus qp_project(const QiRelation *law, uint64_t before, QpEvidence evidence,
                    uint64_t after, unsigned fields, QpProjection *out);

QpHistory *qp_history_new(const QiRelation *law);
void qp_history_free(QpHistory *history);
QwStatus qp_append(QpHistory *history, const QpInput *input);
uint64_t qp_steps(const QpHistory *history);
uint64_t qp_first(const QpHistory *history); /* first retained step, or steps + 1 */
size_t qp_history_bytes(const QpHistory *history);
QwStatus qp_event(const QpHistory *history, uint64_t step, uint32_t lane, QpEvent *out);
/* Visit one subject's evidence in ascending order over (from, through].
 * A range extending before the retained prefix returns QW_ETIME. */
QwStatus qp_between(const QpHistory *history, uint32_t lane, int64_t from, int64_t through,
                    bool (*visit)(const QpEvent *, void *), void *ctx);

/* A joint subscription. An empty selection withdraws all answers.
 * A field change withdraws the previous schema before inserting the new
 * tuples, even if their integer encodings coincide. */
typedef enum { QP_CONTINUOUS, QP_INCREMENTAL, QP_DEFERRED, QP_AUTO, QP_COMPOSED, QP_FIDELITY } QpPolicy;
typedef struct {
    QpPolicy policy;
    unsigned workers; /* maximum including caller, zero means one */
    uint64_t seed;
    const QiOptions *world_options; /* borrowed with the kernel registry */
    uint64_t promotion_limit; /* replay work reserve, zero for no limit */
    bool measure; /* optional wall times for publication and worker waits */
} QpOptions;
typedef struct {
    size_t live, evidence, validation, view, delivery, workers;
    size_t thread_stacks; /* separate OS reservation, excluded from qp_memory */
} QpStorage;
const char *qp_policy_name(QpPolicy policy);
typedef struct { uint32_t lane; uint64_t tuples; } QpRow;
typedef struct { uint32_t lane; uint64_t remove, add; } QpDelta;
typedef struct {
    uint64_t step;
    int64_t time;
    QpDelta delta;
} QpRevision;
typedef struct {
    uint64_t subscription, previous, revision, step, lineage;
    bool restart;
    int64_t time;
    unsigned old_fields, fields;
    uint32_t count;
    const QpDelta *changes;
    uint64_t work, restored, validations, promoted;
    QpPolicy policy;
    uint64_t wait_ns, delivery_ns, rules_ns;
    uint64_t contributions; /* signed base changes before consolidation */
    size_t partial_bytes;
    unsigned partitions; /* maximum disjoint ranges processed at once */
    unsigned groups[3]; /* continuous, incremental and deferred groups */
    const char *reason;
    const char *representation, *from;
    uint64_t map_work;
    size_t switch_bytes;
    QrelFrame relations;
    uint32_t corrections;
    const QpRevision *revised;     /* signed changes at their original valid times */
} QpFrame;
typedef struct {
    unsigned fields;
    bool all;
    uint32_t count;
    const uint32_t *lanes;
} QpSelection;
typedef struct QpMonitor QpMonitor;
typedef struct QpReplica QpReplica;
typedef struct QpCheckpoint QpCheckpoint;
typedef struct {
    uint32_t replay, editable, required;
    bool prefix; /* a validation checkpoint must cover the earlier prefix */
} QpRetention;
/* Upper bound on table visits to rebuild the predictive state of all
 * lanes. UINT64_MAX denotes a missing certificate or capacity. */
uint64_t qp_reserve(const QiRelation *law);
QpRetention qp_retention(const QiRelation *law);
QwStatus qp_checkpoint(const QpMonitor *m, QpCheckpoint **out);
void qp_forget(QpCheckpoint *saved);
size_t qp_checkpoint_bytes(const QpCheckpoint *saved);
/* Restore on the same immutable program. The signed replacement is
 * relative to the current public view. Failure leaves *m unchanged. */
QwStatus qp_restore(QpMonitor **m, const QpCheckpoint *saved, const QpFrame **out);

QpMonitor *qp_open(const QIr *ir, uint64_t subscription);
QwStatus qp_open_with(const QIr *ir, uint64_t subscription, const QpOptions *opt, QpMonitor **out);
/* A non-NULL reason prevents a split. Thread creation can also make a
 * monitor fall back to serial execution. Calls on a monitor are serial. */
const char *qp_serial_reason(const QIr *ir);
unsigned qp_workers(const QpMonitor *m);
size_t qp_memory(const QpMonitor *m); /* total retained monitor bytes */
QpStorage qp_storage(const QpMonitor *m);
void qp_close(QpMonitor *m);
const QpHistory *qp_history(const QpMonitor *m);
const QpRow *qp_view(const QpMonitor *m, uint32_t *count);
QwStatus qp_state(const QpMonitor *m, uint32_t lane, uint64_t *states);
/* A successful request replaces the previous frame. Refusal preserves it. */
QwStatus qp_select(QpMonitor *m, const QpSelection *selection, const QpFrame **out);
QwStatus qp_advance(QpMonitor *m, const QpInput *input, const QpFrame **out);

/* Replace the reading of a retained lane. A zero known mask withdraws
 * the reading. A correction cannot change the command or advance time. */
QwStatus qp_correct(QpMonitor *m, uint64_t step, uint32_t lane, QpBits reading, const QpFrame **out);
QwStatus qp_recall(const QpMonitor *m, uint64_t step, uint32_t lane, uint64_t *states);

QpReplica *qp_replica(const QiRelation *r, uint64_t subscription);
void qp_release(QpReplica *v);
QwStatus qp_apply(QpReplica *v, const QpFrame *f);
int64_t qp_support(const QpReplica *v, uint32_t table, uint32_t key);
uint64_t qp_tuples(const QpReplica *v, uint32_t lane);

/* A family advances one history for multiple independently versioned
 * views. Supply increasing nonzero IDs for new readers. A selection
 * affects only that reader. Consume each frame before the next update. */
typedef struct QpFamily QpFamily;
typedef struct {
    uint64_t requested, unique, work, replays;
    size_t retained, peak;
} QpSharedCost;
QwStatus qp_family_open(const QIr *ir, const QpOptions *opt, QpFamily **out);
void qp_family_close(QpFamily *family);
QwStatus qp_family_select(QpFamily *family, uint64_t reader, const QpSelection *selection);
QwStatus qp_family_detach(QpFamily *family, uint64_t reader);
QwStatus qp_family_advance(QpFamily *family, const QpInput *input);
const QpFrame *qp_delivery(const QpFamily *family, uint64_t reader);
QpSharedCost qp_family_cost(const QpFamily *family);
#endif
