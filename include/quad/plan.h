#ifndef QUAD_PLAN_H
#define QUAD_PLAN_H

#include "quad/observe.h"

/* The exact finite evaluator. Bit positions follow declaration names
 * in lexical order within each role. A bit in a state set names a whole
 * tuple. The program owns all descriptors and strings. */
enum { QP_REGISTERS = 6, QP_COMMANDS = 3, QP_SENSORS = 3, QP_FIELDS = 6,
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
    bool total, deterministic;
} QiRelation;

/* Unknown bits must have zero payload. A missing reading, a supplied
 * zero and a derived answer are distinct. Overrides replace a packet. */
typedef struct { uint8_t value, known; } QpBits;
typedef struct { QpBits command, reading; } QpEvidence;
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
#endif
