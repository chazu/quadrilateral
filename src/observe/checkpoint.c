#include "observe/monitor.h"
#include "quad/fidelity.h"
#include "observe/facts.h"
#include <stdlib.h>
#include <string.h>

struct QpCheckpoint {
    const QIr *ir;
    uint64_t id;
    QpOptions options;
    QpGroups *groups;
    QpSparse *sparse;
    QpDetail *detail;
    QrelStore *relations;
    QpHistory *history;
    uint64_t *seed;
    uint32_t complete;
    bool projected, live;
    QpSelection selection;
    uint32_t lanes[];
};

QpRetention qp_retention(const QiRelation *law)
{
    uint32_t h=law->recovery.predictive;
    /* Reconstructing a suffix from scratch after edits requires the
     * prefix just before the editable window. The shorter checkpoint
     * alternative retains that validation state explicitly. */
    uint32_t required=h>=QP_UNKNOWN ? h : h+law->edits;
    return (QpRetention){h,law->edits,required,law->edits!=0};
}

void qp_forget(QpCheckpoint *saved)
{
    if (!saved) return;
    qp_history_free(saved->history);
    qp_groups_free(saved->groups);
    free(saved->sparse);
    qp_detail_close(saved->detail);
    qrel_free(saved->relations);
    free(saved->seed);
    free(saved);
}

size_t qp_checkpoint_bytes(const QpCheckpoint *saved)
{
    if (!saved) return 0;
    return sizeof *saved + qp_sparse_bytes(saved->sparse) + qp_detail_bytes(saved->detail) + qrel_bytes(saved->relations) + qp_groups_bytes(saved->groups) + saved->selection.count*sizeof *saved->lanes +
           qp_history_bytes(saved->history) + (saved->seed ? saved->ir->relation->lanes*sizeof *saved->seed : 0);
}

QwStatus qp_checkpoint(const QpMonitor *m, QpCheckpoint **out)
{
    if (!out || !m) return QW_ENAME;
    *out=NULL;
    unsigned count=m->count==m->law->lanes ? 0 : m->count;
    QpCheckpoint *p=calloc(1,sizeof *p+count*sizeof *p->lanes);
    if (!p) return QW_ENOMEM;
    p->ir=m->ir;
    p->id=m->frame.subscription;
    if (m->detail) {
        QwStatus st=qp_detail_copy(m,m->detail,&p->detail);
        if (st) { qp_forget(p); return st; }
    }
    if (m->sparse && !(p->sparse=qp_sparse_copy(m->sparse))) { qp_forget(p); return QW_ENOMEM; }
    if (m->groups && !(p->groups=qp_groups_copy(m->groups))) { qp_forget(p); return QW_ENOMEM; }
    if (m->relations && !(p->relations=qrel_clone(m->relations))) { qp_forget(p); return QW_ENOMEM; }
    p->options=m->opt;
    p->history=qp_clone_history(m->history);
    p->complete=m->complete;
    p->projected=m->projected;
    p->live=m->live!=NULL;
    if (!p->history) { qp_forget(p); return QW_ENOMEM; }
    p->selection=(QpSelection){m->frame.fields, m->count==m->law->lanes,count,p->lanes};
    for (unsigned i=0; i<count; i++) p->lanes[i]=m->view[i].lane;
    /* One anchor supports every legal edit. Do not copy both ends.
     * A cold, append-only checkpoint has no per-lane state vector. */
    const uint64_t *seed=m->anchor ? m->anchor : m->live;
    if (seed && m->history->steps>m->history->used) {
        size_t n=m->law->lanes*sizeof *p->seed;
        p->seed=malloc(n);
        if (!p->seed) { qp_forget(p); return QW_ENOMEM; }
        memcpy(p->seed,seed,n);
    }
    *out=p;
    return QW_OK;
}

static QwStatus recover_until(QpMonitor *m, const QpCheckpoint *p, uint64_t *work)
{
    const QiRelation *r=m->law;
    QpHistory *h=qp_clone_history(p->history);
    if (!h) return QW_ENOMEM;
    qp_history_free(m->history);
    m->history=h;
    m->complete=p->complete;
    m->projected=p->projected;
    qp_detail_close(m->detail);
    m->detail=NULL;
    if (p->detail) {
        QwStatus st=qp_detail_copy(m,p->detail,&m->detail);
        if (st) return st;
    }
    free(m->sparse);
    m->sparse=p->sparse ? qp_sparse_copy(p->sparse) : NULL;
    if (p->sparse && !m->sparse) return QW_ENOMEM;
    qp_groups_free(m->groups);
    m->groups=p->groups ? qp_groups_copy(p->groups) : NULL;
    if (p->groups && !m->groups) return QW_ENOMEM;
    if (!p->live) {
        free(m->live);
        m->live=NULL;
        return QW_OK;
    }
    if (!m->live) {
        m->live=malloc(r->lanes*sizeof *m->live);
        if (!m->live) return QW_ENOMEM;
    }
    for (unsigned lane=0; lane<r->lanes; lane++) {
        uint64_t x=p->seed ? p->seed[lane] : r->prior & r->legal;
        if (m->anchor) m->anchor[lane]=x;
        if (m->anchor || !p->seed) for (uint64_t j=qp_first(h); j<=h->steps; j++) {
            x=qp_image(r,x,qp_decode(r,qp_row(h,j),lane),work);
            if (!x) return QW_ESNAPSHOT;
        }
        m->live[lane]=x;
    }
    return QW_OK;
}

QwStatus qp_restore(QpMonitor **owner, const QpCheckpoint *p, const QpFrame **out)
{
    if (!owner || !*owner || !p || !out) return QW_ENAME;
    QpMonitor *old=*owner;
    if (old->ir!=p->ir || old->frame.subscription!=p->id || old->frame.lineage==UINT64_MAX)
        return QW_ESNAPSHOT;
    QpMonitor *m=NULL;
    QwStatus st=qp_open_with(p->ir,p->id,&p->options,&m);
    if (st) return st;
    uint64_t work=0;
    st=recover_until(m,p,&work);
    const QpFrame *intermediate=NULL;
    if (m->detail) m->opt.policy=QP_FIDELITY;
    if (!st) st=qp_select(m,&p->selection,&intermediate);
    m->opt.policy=p->options.policy;
    if (!st) st=qp_detail_lineage(m,old);
    if (st) { qp_close(m); return st; }
    QpFrame f={.subscription=p->id, .previous=old->frame.revision, .revision=old->frame.revision+1,
               .lineage=old->frame.lineage+1, .restart=true, .step=m->history->steps, .time=m->history->now,
               .old_fields=old->frame.fields, .fields=p->selection.fields, .reason="restart",
               .work=work+m->frame.work, .restored=m->frame.restored,
               .policy=m->detail ? QP_FIDELITY : m->groups ? QP_COMPOSED : m->sparse || m->opt.policy==QP_INCREMENTAL ? QP_INCREMENTAL : m->live ? QP_CONTINUOUS : QP_DEFERRED};
    /* The old view stays owned by the public monitor until every
     * allocation and validation of its replacement has succeeded. */
    QpRow *view=m->view;
    unsigned count=m->count;
    m->view=NULL;
    m->count=old->count;
    if (old->count) {
        m->view=malloc(old->count*sizeof *m->view);
        if (!m->view) { free(view); qp_close(m); return QW_ENOMEM; }
        memcpy(m->view,old->view,old->count*sizeof *m->view);
    }
    if (old->relations) {
        const QiRelations *s=old->ir->relations;
        memcpy(m->relations->counts,old->relations->counts,s->tables*s->keys*sizeof(int64_t));
    }
    m->restart=p->relations;
    st=qp_publish(m,f,view,count,out);
    m->restart=NULL;
    if (st) { free(view); qp_close(m); return st; }
    *owner=m;
    qp_close(old);
    return QW_OK;
}
