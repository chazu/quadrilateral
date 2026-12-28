#ifndef QUAD_MONITOR_H
#define QUAD_MONITOR_H
#include "observe/finite.h"

struct QpMonitor {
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
#endif
