#ifndef QUAD_FACTS_H
#define QUAD_FACTS_H
#include "quad/plan.h"

struct QrelStore {
    const QiRelations *schema;
    int64_t *counts;
    uint64_t step;
    QrelMethod method;
    QrelFrame last;
};
QwStatus qrel_parallel(const QpMonitor *m, const QpRow *rows, uint32_t count, bool advance, QpFrame *f);
QwStatus qrel_project(const QrelStore *s, const QpRow *view, uint32_t count, unsigned fields,
                      bool advance, QrelFrame *out);
QwStatus qrel_validate(const QrelStore *s, const QrelFrame *frame, bool snapshot);
void qrel_accept(QrelStore *s, const QrelFrame *frame, bool snapshot);
QwStatus qrel_sample(const QrelStore *s, const QoValue *old, const QoFrame *frame,
                     bool advance, QrelFrame *result);
QwStatus qrel_snapshot(const QrelStore *s, QrelFrame *out);
void qrel_dispose(QrelFrame *out);
QwStatus qrel_closure(const QiRule *r, unsigned n, const int64_t *before, const int64_t *old,
                      const int64_t *base, int64_t *result, QrelFrame *stats);
QrelStore *qrel_clone(const QrelStore *s);
QwStatus qrel_difference(const QrelStore *s, const QrelStore *old, QrelFrame *out);
#endif
