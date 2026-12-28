#ifndef QUAD_HISTORY_H
#define QUAD_HISTORY_H
#include "quad/plan.h"

typedef struct {
    int64_t before, after;
    QpEvidence base;
    uint32_t count;
    bool packed;
    void *data;
} QpRecord;

struct QpHistory {
    const QiRelation *law;
    size_t bytes;
    uint64_t steps;
    int64_t now;
    uint32_t capacity, used;
    QpRecord rows[];
};

QpHistory *qp_ring(const QiRelation *law, unsigned capacity);
bool qp_valid(const QiRelation *r, QpEvidence e);
QwStatus qp_encode(const QiRelation *r, int64_t before, const QpInput *in, QpRecord *out);
QpEvidence qp_decode(const QiRelation *r, const QpRecord *row, uint32_t lane);
void qp_accept(QpHistory *h, QpRecord row);
void qp_replace(QpHistory *h, uint64_t step, QpRecord row);
const QpRecord *qp_row(const QpHistory *h, uint64_t step);
QpHistory *qp_clone_history(const QpHistory *h);
#endif
