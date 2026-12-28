#ifndef QUAD_MONITOR_H
#define QUAD_MONITOR_H
#include "observe/finite.h"

typedef struct QpTeam QpTeam;
typedef struct QpSparse QpSparse;
struct QpMonitor {
    QpTeam *team;
    QpSparse *sparse;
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
typedef QwStatus (*QpRange)(void *ctx, unsigned rank, uint32_t begin, uint32_t end, QpFrame *cost);
uint64_t qp_now_ns(void);
bool qp_shareable(const QiRelation *r);
QpSparse *qp_sparse_new(const QiRelation *r);
QpSparse *qp_sparse_copy(const QpSparse *v);
size_t qp_sparse_bytes(const QpSparse *v);
uint64_t qp_sparse_state(const QpSparse *v, unsigned lane);
bool qp_can_share(const QpMonitor *m, const QpInput *in);
QwStatus qp_sparse_step(QpMonitor *m, const QpInput *in, QpFrame f, const QpFrame **out);
QpTeam *qp_team_new(unsigned workers);
void qp_team_free(QpTeam *team);
size_t qp_team_bytes(const QpTeam *team);
size_t qp_team_stacks(const QpTeam *team);
/* Each task writes only its range of private candidate storage. Grain
 * sets the required alignment in lanes, for example eight packed codes. */
QwStatus qp_parallel(const QpMonitor *m, uint32_t count, unsigned grain, QpRange run, void *ctx, QpFrame *frame);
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
