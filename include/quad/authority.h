#ifndef QUAD_AUTHORITY_H
#define QUAD_AUTHORITY_H
#include "quad/plan.h"

/* A scheduled world input or switch belongs to a successor boundary.
 * The immutable program owns all indices and strings used in replay. */
typedef struct {
    const char *name;
    uint32_t at, cell, owner, model;
    QInterval value;
} QiScheduled;
typedef struct QiAuthority {
    const char *name;
    uint32_t allowed;         /* mask of permitted commands */
    uint32_t corrections;
    uint32_t scheduled;
    QiScheduled *schedule;
    uint64_t winning;
    uint8_t removed[QP_STATES], defeating[QP_STATES];
    uint8_t choice[QP_STATES][QP_INPUTS];
} QiAuthority;

/* Full-state observation. The environment acts before the owner chooses
 * a whole successor. A nonwinning state carries a counterstrategy. */
QwStatus qa_strategy(const QiRelation *law, uint32_t allowed, QiAuthority *out);
QwStatus qa_choose(const QiRelation *law, unsigned state, unsigned command,
                   uint64_t *legal, unsigned *choice);

typedef enum { QA_START, QA_STEP, QA_END } QaAction;
typedef struct {
    QaAction action;
    unsigned input;
    bool check;
    unsigned expected; /* postcondition only, never an input to selection */
} QaCommand;
typedef struct {
    QaCommand command;
    uint64_t lifetime;
    int64_t tick;
    unsigned state, answer;
} QaRecord;
typedef struct {
    uint32_t position; /* one-based */
    QaRecord remove, add; /* lifetime zero denotes absence */
} QaChange;
typedef struct {
    uint64_t previous, revision;
    int64_t time;
    uint32_t length, count;
    const QaChange *changes;
    QaRecord prior, live;
    QoFrame observations;
    QpDelta joint; /* lane zero, projected over all declared fields */
} QaFrame;
typedef struct QaSession QaSession;

/* Sessions borrow the immutable program and kernel registry. The world
 * and frame are read-only and remain valid until the next commit. */
QwStatus qa_open(const QIr *ir, uint64_t seed, const QiOptions *opt, QaSession **out);
void qa_close(QaSession *s);
const QWorld *qa_world(const QaSession *s);
const QaRecord *qa_history(const QaSession *s, uint32_t *size);
uint64_t qa_revision(const QaSession *s);
QwStatus qa_commit(QaSession *s, uint64_t parent, const QaCommand *commands,
                   size_t count, const QaFrame **out);
/* Require a current timeline prediction before committing a step.
 * Its certified range must cover the successor. The normal world
 * scheduler and all postconditions still run on the private branch. */
QwStatus qa_commit_if(QaSession *s, uint64_t parent, const QtPermit *permit,
                      QaCommand step, const QaFrame **out);
/* Each session has one reusable in-memory checkpoint. A mark is not a
 * publication. A restore emits signed changes from the current revision. */
QwStatus qa_correct(QaSession *s, uint64_t parent, uint32_t position,
                    QaCommand replacement, const QaFrame **out);
QwStatus qa_mark(QaSession *s);
QwStatus qa_restore(QaSession *s, uint64_t parent, const QaFrame **out);
typedef struct QaReader QaReader;
QaReader *qa_reader(const QiRelation *law);
void qa_reader_free(QaReader *reader);
QwStatus qa_apply(QaReader *reader, const QaFrame *frame);
const QaRecord *qa_replica_log(const QaReader *reader, uint32_t *length);
const QpHistory *qa_evidence(const QaSession *s);
const QoReplica *qa_observations(const QaReader *reader);
bool qa_verify(const QaSession *s);
#endif
