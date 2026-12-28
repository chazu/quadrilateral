#ifndef QUAD_MONITOR_H
#define QUAD_MONITOR_H
#include "observe/finite.h"

struct QpMonitor {
    struct QpGroups *groups;
    struct QpDetail *detail;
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
typedef struct QpDetail QpDetail;
QwStatus qp_detail_open(QpMonitor *m);
void qp_detail_close(QpDetail *d);
size_t qp_detail_bytes(const QpDetail *d);
QwStatus qp_detail_copy(const QpMonitor *m, const QpDetail *source, QpDetail **out);
QwStatus qp_detail_state(const QpMonitor *m, uint32_t lane, uint64_t *state);
QwStatus qp_detail_select(QpMonitor *m, const QpSelection *v, uint32_t choice, const QpFrame **out);
QwStatus qp_detail_step(QpMonitor *m, const QpRecord *row, QpFrame f, const QpFrame **out);
QwStatus qp_detail_lineage(QpMonitor *m, const QpMonitor *previous);
#endif
