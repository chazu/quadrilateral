#include "observe/monitor.h"
#include <stdlib.h>

/* Project once per distinct lane. Each subscriber retains its own last
 * delivered rows, so a change of demand never mutates a different view. */
typedef struct Member {
    struct Member *next;
    unsigned fields;
    uint32_t count, capacity;
    QpRow *rows;
    QpDelta *delta;
    QpFrame frame;
} Member;

struct QpFamily {
    QpMonitor *shared;
    Member *first;
    uint64_t highest;
    QpSharedCost cost;
};

static void release(Member *m)
{
    if (!m) return;
    free(m->rows);
    free(m->delta);
    free(m);
}

void qp_family_close(QpFamily *f)
{
    if (!f) return;
    while (f->first) {
        Member *next=f->first->next;
        release(f->first);
        f->first=next;
    }
    qp_close(f->shared);
    free(f);
}

QwStatus qp_family_open(const QIr *ir, const QpOptions *opt, QpFamily **out)
{
    if (!out) return QW_ENAME;
    *out=NULL;
    if (ir && ir->relations) return QW_EINAPPLICABLE;
    QpFamily *f=calloc(1,sizeof *f);
    if (!f) return QW_ENOMEM;
    QwStatus st=qp_open_with(ir,1,opt,&f->shared);
    if (st) { free(f); return st; }
    *out=f;
    return QW_OK;
}

const QpFrame *qp_delivery(const QpFamily *f, uint64_t id)
{
    if (f) for (Member *m=f->first; m; m=m->next)
        if (m->frame.subscription==id) return &m->frame;
    return NULL;
}

static uint64_t project(uint64_t tuples, unsigned fields)
{
    uint64_t result=0;
    while (tuples) result|=qp_bit(qp_first_bit(&tuples)&fields);
    return result;
}

/* All row storage is reserved before the shared commit. A normal
 * advance can replace a member's answers in place. */
static void deliver(const QpFamily *f, Member *m, const Member *old)
{
    const QpMonitor *s=f->shared;
    uint32_t n=old ? old->count : 0;
    QpFrame frame={.subscription=m->frame.subscription, .lineage=1,
        .previous=old ? old->frame.revision : 0, .time=s->frame.time, .step=s->frame.step,
        .fields=m->fields, .old_fields=old ? old->fields : qp_fields(s->law), .changes=m->delta,
        .reason="shared", .policy=s->frame.policy};
    frame.revision=frame.previous+1;
    bool schema=frame.old_fields!=frame.fields;
    for (uint32_t i=0,j=0,k=0; i<n || j<m->count;) {
        uint32_t a=i<n ? old->rows[i].lane : UINT32_MAX;
        uint32_t b=j<m->count ? m->rows[j].lane : UINT32_MAX;
        uint64_t before=a<=b ? old->rows[i++].tuples : 0, after=0;
        if (b<=a) {
            while (k<s->count && s->view[k].lane<b) k++;
            after=project(s->view[k].tuples,m->fields);
            m->rows[j++].tuples=after;
        }
        if (schema || before!=after)
            m->delta[frame.count++]=(QpDelta){a<b ? a:b,schema ? before : before&~after,
                                             schema ? after : after&~before};
    }
    m->frame=frame;
}

static void account(QpFamily *f, bool advance)
{
    size_t bytes=sizeof *f+qp_memory(f->shared);
    for (Member *member=f->first; member; member=member->next) {
        bytes+=sizeof *member+member->count*sizeof(QpRow)+member->capacity*sizeof(QpDelta);
        if (advance) f->cost.requested+=member->count;
    }
    f->cost.retained=bytes;
    if (bytes>f->cost.peak) f->cost.peak=bytes;
    if (advance) f->cost.unique+=f->shared->count;
    f->cost.work+=f->shared->frame.work;
    f->cost.replays+=f->shared->frame.restored;
}

QpSharedCost qp_family_cost(const QpFamily *f) { return f ? f->cost : (QpSharedCost){0}; }

static Member **lookup(QpFamily *f, uint64_t id)
{
    Member **at=&f->first;
    while (*at && (*at)->frame.subscription<id) at=&(*at)->next;
    return at;
}

QwStatus qp_family_select(QpFamily *f, uint64_t id, const QpSelection *v)
{
    if (!f || !id || !v) return QW_ENAME;
    uint32_t n=f->shared->law->lanes;
    if (!n || v->count>n || (v->count && (!v->lanes || v->all)) ||
        (v->fields & ~qp_fields(f->shared->law))) return QW_ETYPE;
    Member **at=lookup(f,id);
    Member *prior=(*at && (*at)->frame.subscription==id) ? *at : NULL;
    if (!prior && id<=f->highest) return QW_ENAME;
    if (prior && prior->frame.revision==UINT64_MAX) return QW_ETIME;
    Member *m=calloc(1,sizeof *m);
    if (!m) return QW_ENOMEM;
    m->frame.subscription=id;
    m->count=v->all ? n : v->count;
    m->capacity=m->count+(prior ? prior->count : 0);
    m->fields=v->fields;
    m->rows=m->count ? calloc(m->count,sizeof *m->rows) : NULL;
    m->delta=m->capacity ? calloc(m->capacity,sizeof *m->delta) : NULL;
    if ((m->count && !m->rows) || (m->capacity && !m->delta)) { release(m); return QW_ENOMEM; }
    for (uint32_t i=0; i<m->count; i++) {
        m->rows[i].lane=v->all ? i : v->lanes[i];
        if (m->rows[i].lane>=n || (i && m->rows[i-1].lane>=m->rows[i].lane)) { release(m); return QW_ENAME; }
    }
    uint32_t *lanes=malloc(n*sizeof *lanes);
    bool *used=calloc(n,sizeof *used);
    if (!lanes || !used) { free(lanes); free(used); release(m); return QW_ENOMEM; }
    QpSelection union_view={.lanes=lanes};
    m->next=f->first;
    for (Member *p=m; p; p=p->next) if (p!=prior && p->count) {
        union_view.fields|=p->fields;
        for (unsigned i=0; i<p->count; i++) used[p->rows[i].lane]=true;
    }
    for (unsigned i=0; i<n; i++) if (used[i]) lanes[union_view.count++]=i;
    free(used);
    const QpFrame *shared;
    QwStatus st=qp_select(f->shared,&union_view,&shared);
    free(lanes);
    if (st) { release(m); return st; }
    deliver(f,m,prior);
    m->next=prior ? prior->next : *at;
    *at=m;
    release(prior);
    if (id>f->highest) f->highest=id;
    account(f,false);
    return QW_OK;
}

QwStatus qp_family_detach(QpFamily *f, uint64_t id)
{
    if (!f || !qp_delivery(f,id)) return QW_ENAME;
    Member **at=lookup(f,id);
    Member *old=*at;
    if (old->count) return QW_ELIFE; /* deliver the withdrawal first */
    *at=old->next;
    f->cost.retained-=sizeof *old+old->capacity*sizeof(QpDelta);
    release(old);
    return QW_OK;
}

QwStatus qp_family_advance(QpFamily *f, const QpInput *in)
{
    if (!f) return QW_ENAME;
    for (Member *p=f->first; p; p=p->next) if (p->frame.revision==UINT64_MAX) return QW_ETIME;
    const QpFrame *frame;
    QwStatus st=qp_advance(f->shared,in,&frame);
    if (st) return st;
    for (Member *p=f->first; p; p=p->next) deliver(f,p,p);
    account(f,true);
    return QW_OK;
}
