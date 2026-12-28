#ifndef QUAD_MONITOR_H
#define QUAD_MONITOR_H
#include "observe/finite.h"

struct QpMonitor {
    struct QpGroups *groups;
    QrelStore *relations;
    const QrelStore *restart;
    const QIr *ir;
    const QiRelation *law;
    QpHistory *history;
    QpOptions opt;
    uint32_t complete;
    uint8_t *stable;
    QpEvidence previous;
    bool projected;
    size_t delta_cap, retro_cap;
    uint64_t *live, *anchor;
    QpRevision *retro;
    QpRow *view;
    uint32_t count;
    QpFrame frame;
    QpDelta *delta;
};
QwStatus qp_publish(QpMonitor *m, QpFrame f, QpRow *view, uint32_t n, const QpFrame **out);
typedef struct QpGroups QpGroups;
QpGroups *qp_groups_new(const QiRelation *r);
QpGroups *qp_groups_copy(const QpGroups *g);
void qp_groups_free(QpGroups *g);
size_t qp_groups_bytes(const QpGroups *g);
unsigned qp_group_value(const QpMonitor *m, unsigned lane, unsigned fields, QpFrame *f);
QwStatus qp_group_step(QpMonitor *m, const QpRecord *row, QpFrame f, const QpFrame **out);
#endif
