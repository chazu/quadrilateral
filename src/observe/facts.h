#ifndef QUAD_FACTS_H
#define QUAD_FACTS_H
#include "quad/plan.h"

typedef struct QrelStore {
    const QiRelations *schema;
    int64_t *counts;
} QrelStore;

QrelStore *qrel_new(const QiRelations *schema);
void qrel_free(QrelStore *s);
size_t qrel_bytes(const QrelStore *s);
int64_t qrel_support(const QrelStore *s, uint32_t table, uint32_t key);
QwStatus qrel_validate(const QrelStore *s, const QrelFrame *frame, bool snapshot);
void qrel_accept(QrelStore *s, const QrelFrame *frame, bool snapshot);
QwStatus qrel_sample(const QrelStore *s, const QoValue *old, const QoFrame *frame,
                     bool advance, QrelFrame *result);
QwStatus qrel_snapshot(const QrelStore *s, QrelFrame *out);
void qrel_dispose(QrelFrame *out);
#endif
