#ifndef QUAD_OBSERVE_H
#define QUAD_OBSERVE_H
#include "quad/relation.h"
#include "quad/time.h"

/* Observations read a settled boundary. The program and its world must
 * outlive the queries. A missing row differs from unknown truth. */
typedef enum { QO_ABSENT, QO_TRUTH, QO_NAME, QO_QUANTA, QO_DECIMAL, QO_FORECAST, QO_EVENT } QoKind;
typedef enum { QO_FALSE = 1, QO_TRUE = 2, QO_UNKNOWN = 3 } QoTruth;
typedef struct {
    QoKind kind;
    uint64_t lifetime;             /* zero without a live instance */
    const QiKind *unit;
    union { QoTruth truth; const char *name; QInterval quanta; QDecIv decimal; QwForecast forecast; QtEvent event; };
} QoValue;

uint32_t qo_find(const QIr *ir, const char *name); /* QI_NONE if absent */
QwStatus qo_read(const QIr *ir, const QWorld *w, uint32_t index, QoValue *out);
void qo_format(QoValue value, char *out, size_t size);

typedef struct QoStream QoStream;
typedef struct QoReplica QoReplica;
typedef struct { uint32_t field; QoValue remove, add; } QoChange;
typedef struct {
    const QIr *ir;
    uint64_t subscription, lineage, previous, revision;
    int64_t time;
    bool snapshot, rebranch;
    uint32_t count, reads, invalidations;
    const QoChange *changes;
    QrelFrame relations;
} QoFrame;

/* The caller assigns a nonzero identity. The IR must outlive the stream
 * and any replicas. Demand is an array of nobservations flags, or NULL
 * for all fields. Every successful sample advances the revision. A frame
 * remains valid until its slot in the history ring is overwritten. */
QoStream *qo_subscribe(const QIr *ir, uint64_t id, size_t capacity);
void qo_unsubscribe(QoStream *s);
void qo_force_scan(QoStream *s, bool on); /* reread every selected field */
size_t qo_storage(const QoStream *s); /* owned bytes, excluding allocator overhead */
QwStatus qo_sample(QoStream *s, const QWorld *w, const bool *demand, const QoFrame **out);

QoReplica *qo_replica(const QIr *ir, uint64_t id);
void qo_release(QoReplica *r);
/* Deliver one retained revision, NULL when current, or a replacement
 * snapshot after a gap or restore. Consume before the next stream call. */
QwStatus qo_follow(QoStream *s, const QoReplica *reader, const QoFrame **out);
QwStatus qo_apply(QoReplica *r, const QoFrame *frame);
uint64_t qo_revision(const QoReplica *r);
const QoValue *qo_at(const QoReplica *r, uint32_t index);
int64_t qo_support(const QoReplica *r, uint32_t table, uint32_t key);
bool qo_equal(QoValue a, QoValue b);
#endif
