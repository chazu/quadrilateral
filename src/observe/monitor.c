#include "observe/monitor.h"
#include <stdlib.h>
#include <string.h>

struct QpReplica {
    const QiRelation *r;
    uint64_t id, revision, step;
    int64_t time;
    unsigned fields;
    uint64_t tuples[];
};

QpReplica *qp_replica(const QiRelation *r, uint64_t id)
{
    if (!r || !id || r->lanes > QP_LANES) return NULL;
    QpReplica *v = calloc(1,sizeof *v + r->lanes*sizeof *v->tuples);
    if (v) { v->r=r; v->id=id; v->fields=qp_fields(r); }
    return v;
}

void qp_release(QpReplica *v) { free(v); }
uint64_t qp_tuples(const QpReplica *v, uint32_t lane)
{
    return v && lane < v->r->lanes ? v->tuples[lane] : 0;
}

static bool fits(uint64_t tuples, unsigned fields)
{
    while (tuples) if (qp_first_bit(&tuples) & ~fields) return false;
    return true;
}

QwStatus qp_apply(QpReplica *v, const QpFrame *f)
{
    if (!v || !f || f->subscription != v->id || f->old_fields != v->fields ||
        (f->fields & ~qp_fields(v->r)) || f->count > v->r->lanes || (f->count && !f->changes)) return QW_ETYPE;
    if (f->previous != v->revision || f->revision != v->revision+1 || f->time < v->time ||
        f->step != v->step + (f->time > v->time)) return QW_ETIME;
    for (uint32_t i=0; i<f->count; i++) {
        const QpDelta *d = &f->changes[i];
        if (d->lane >= v->r->lanes || (i && d->lane <= d[-1].lane) ||
            !fits(d->add, f->fields) || !fits(d->remove, f->old_fields)) return QW_ETYPE;
        uint64_t old = v->tuples[d->lane];
        if ((old & d->remove) != d->remove || ((old & ~d->remove) & d->add) ||
            (f->old_fields != f->fields && old != d->remove)) return QW_ESNAPSHOT;
    }
    if (f->old_fields != f->fields) {
        uint32_t j=0;
        for (uint32_t i=0; i<v->r->lanes; i++) {
            if (j < f->count && f->changes[j].lane == i) j++;
            else if (v->tuples[i]) return QW_ESNAPSHOT;
        }
    }
    for (uint32_t i=0; i<f->count; i++) {
        const QpDelta *d=&f->changes[i];
        v->tuples[d->lane] = (v->tuples[d->lane] & ~d->remove) | d->add;
    }
    v->revision=f->revision;
    v->fields=f->fields;
    v->time=f->time;
    v->step=f->step;
    return QW_OK;
}

QpMonitor *qp_open(const QIr *ir, uint64_t id)
{
    const QiRelation *r = ir ? ir->relation : NULL;
    if (!r || !id || !(r->prior & r->legal)) return NULL;
    QpMonitor *m = calloc(1,sizeof *m);
    if (!m) return NULL;
    m->ir=ir;
    m->law=r;
    m->history=qp_history_new(r);
    m->live=malloc(r->lanes*sizeof *m->live);
    if (!m->history || !m->live) { qp_close(m); return NULL; }
    for (unsigned i=0; i<r->lanes; i++) m->live[i]=r->prior & r->legal;
    if (r->edits) {
        m->anchor=malloc(r->lanes*sizeof *m->anchor);
        if (!m->anchor) { qp_close(m); return NULL; }
        memcpy(m->anchor,m->live,r->lanes*sizeof *m->anchor);
    }
    m->frame=(QpFrame){.subscription=id, .fields=qp_fields(r)};
    return m;
}

void qp_close(QpMonitor *m)
{
    if (!m) return;
    qp_history_free(m->history);
    free(m->anchor);
    free(m->retro);
    free(m->live);
    free(m->view);
    free(m->delta);
    free(m);
}

const QpHistory *qp_history(const QpMonitor *m) { return m ? m->history : NULL; }

const QpRow *qp_view(const QpMonitor *m, uint32_t *count)
{
    if (count) *count=m ? m->count : 0;
    return m ? m->view : NULL;
}

QwStatus qp_state(const QpMonitor *m, uint32_t lane, uint64_t *states)
{
    if (!m || !states || lane>=m->law->lanes) return QW_ENAME;
    *states=m->live[lane];
    return QW_OK;
}

static QpFrame next_frame(const QpMonitor *m)
{
    return (QpFrame){.subscription=m->frame.subscription, .previous=m->frame.revision,
        .revision=m->frame.revision+1, .step=m->history->steps, .time=m->history->now,
        .old_fields=m->frame.fields, .fields=m->frame.fields};
}

/* Merge ordered row sets into a single revision without exposing an
 * intermediate state to the consumer. Each lane appears at most once. */
static QwStatus publish(QpMonitor *m, QpFrame f, QpRow *view, uint32_t n, const QpFrame **out)
{
    if (!f.revision) return QW_ETIME;
    uint32_t cap=m->count+n;
    if (cap>m->law->lanes) cap=m->law->lanes;
    QpDelta *delta = cap ? malloc(cap*sizeof *delta) : NULL;
    if (cap && !delta) return QW_ENOMEM;
    bool replace=f.fields!=f.old_fields;
    for (uint32_t i=0,j=0; i<m->count || j<n;) {
        uint32_t a=i<m->count ? m->view[i].lane : UINT32_MAX, b=j<n ? view[j].lane : UINT32_MAX;
        uint64_t old=a<=b ? m->view[i++].tuples : 0, now=b<=a ? view[j++].tuples : 0;
        if (!replace && old==now) continue;
        delta[f.count++] = (QpDelta){a<b ? a:b, replace ? old : old&~now, replace ? now : now&~old};
    }
    free(m->view);
    free(m->delta);
    free(m->retro);
    m->retro=NULL;
    m->view=view;
    m->count=n;
    m->delta=delta;
    f.changes=delta;
    m->frame=f;
    *out=&m->frame;
    return QW_OK;
}

QwStatus qp_select(QpMonitor *m, const QpSelection *v, const QpFrame **out)
{
    if (!m || !v || !out || (v->fields & ~qp_fields(m->law)) || (v->all && v->count) ||
        (v->count && !v->lanes) || v->count>m->law->lanes) return QW_ETYPE;
    QpFrame f=next_frame(m);
    f.fields=v->fields;
    unsigned count=v->all ? m->law->lanes : v->count;
    QpRow *fresh=count ? malloc(count*sizeof *fresh) : NULL;
    if (count && !fresh) return QW_ENOMEM;
    for (uint32_t i=0; i<count; i++) {
        unsigned lane=v->all ? i : v->lanes[i];
        if (lane>=m->law->lanes || (i && lane<=fresh[i-1].lane)) {
            free(fresh);
            return QW_ENAME;
        }
        fresh[i]=(QpRow){lane,qp_answers(m->law,m->live[lane],f.fields)};
    }
    QwStatus st=publish(m,f,fresh,count,out);
    if (st) free(fresh);
    return st;
}

static QwStatus from_states(QpMonitor *m, QpFrame f, const uint64_t *states, const QpFrame **out)
{
    QpRow *fresh=m->count ? malloc(m->count*sizeof *fresh) : NULL;
    if (m->count && !fresh) return QW_ENOMEM;
    for (unsigned i=0; i<m->count; i++) {
        unsigned lane=m->view[i].lane;
        fresh[i]=(QpRow){lane,qp_answers(m->law,states[lane],f.fields)};
    }
    QwStatus st=publish(m,f,fresh,m->count,out);
    if (st) free(fresh);
    return st;
}

QwStatus qp_advance(QpMonitor *m, const QpInput *in, const QpFrame **out)
{
    if (!m || !out) return QW_ENAME;
    const QiRelation *r=m->law;
    QpRecord row;
    QwStatus st=qp_encode(r,m->history->now,in,&row);
    if (st) return st;
    QpFrame f=next_frame(m);
    f.time=in->time;
    f.step++;
    uint64_t *next=malloc(r->lanes*sizeof *next);
    if (!next) { free(row.data); return QW_ENOMEM; }
    unsigned j=0;
    for (unsigned i=0; i<r->lanes; i++) {
        QpEvidence e=j<in->count && in->overrides[j].lane==i ? in->overrides[j++].data : in->base;
        next[i]=qp_image(r,m->live[i],e,&f.work);
        if (!next[i]) { st=QW_ECONTRADICTION; break; }
    }
    if (!st) st=from_states(m,f,next,out);
    if (st) {
        free(row.data);
        free(next);
        return st;
    }
    if (m->anchor && m->history->used==m->history->capacity) {
        const QpRecord *expired=qp_row(m->history,qp_first(m->history));
        for (uint32_t i=0; i<r->lanes; i++)
            m->anchor[i]=qp_image(r,m->anchor[i],qp_decode(r,expired,i),&m->frame.work);
    }
    qp_accept(m->history,row);
    free(m->live);
    m->live=next;
    return QW_OK;
}

QwStatus qp_recall(const QpMonitor *m, uint64_t step, uint32_t lane, uint64_t *states)
{
    if (!m || !states || lane>=m->law->lanes) return QW_ENAME;
    if (step==m->history->steps) return qp_state(m,lane,states);
    uint64_t first=qp_first(m->history);
    if (step>m->history->steps || step<first-1 || (!m->anchor && first>1)) return QW_ETIME;
    uint64_t b=m->anchor ? m->anchor[lane] : m->law->prior & m->law->legal;
    for (uint64_t j=first; j<=step; j++) {
        const QpRecord *row=qp_row(m->history,j);
        b=qp_image(m->law,b,qp_decode(m->law,row,lane),NULL);
    }
    *states=b;
    return QW_OK;
}

static bool same_evidence(QpEvidence a, QpEvidence b)
{
    return a.command.known==b.command.known && a.command.value==b.command.value &&
           a.reading.known==b.reading.known && a.reading.value==b.reading.value;
}

static QwStatus substitute(const QiRelation *r, const QpRecord *row, uint32_t lane, QpBits reading, QpRecord *next)
{
    uint32_t n=row->count<r->lanes ? row->count+1 : r->lanes;
    QpOverride *patch=malloc(n*sizeof *patch);
    if (!patch) return QW_ENOMEM;
    QpInput input={.time=row->after,.base=row->base,.overrides=patch};
    for (uint32_t i=0; i<r->lanes; i++) {
        QpEvidence e=qp_decode(r,row,i);
        if (i==lane) e.reading=reading;
        if (!same_evidence(e,row->base)) patch[input.count++]=(QpOverride){i,e};
    }
    QwStatus st=qp_encode(r,row->before,&input,next);
    free(patch);
    return st;
}

QwStatus qp_correct(QpMonitor *m, uint64_t step, uint32_t lane, QpBits reading, const QpFrame **out)
{
    if (!m || !out || lane>=m->law->lanes) return QW_ENAME;
    const QiRelation *r=m->law;
    uint64_t last=m->history->steps;
    if (!step || step>last || last-step>=r->edits || !m->anchor) return QW_ETIME;
    if (!qp_valid(r,(QpEvidence){.reading=reading})) return QW_ETYPE;
    const QpRecord *source=qp_row(m->history,step);
    if (!source) return QW_ETIME;
    QpFrame f=next_frame(m);
    QpRecord replacement;
    QwStatus status=substitute(r,source,lane,reading,&replacement);
    if (status) return status;

    bool visible=false;
    for (uint32_t i=0; i<m->count; i++) if (m->view[i].lane==lane) visible=true;
    QpRevision *changes=visible ? malloc((last-step+1)*sizeof *changes) : NULL;
    if (visible && !changes) { free(replacement.data); return QW_ENOMEM; }
    uint64_t old=m->anchor[lane], fresh=old;
    for (uint64_t i=qp_first(m->history); i<=last; i++) {
        const QpRecord *row=qp_row(m->history,i);
        QpEvidence original=qp_decode(r,row,lane);
        old=qp_image(r,old,original,&f.work);
        fresh=i<step ? old : qp_image(r,fresh,i==step ? qp_decode(r,&replacement,lane) : original,&f.work);
        if (!fresh) { status=QW_ECONTRADICTION; break; }
        if (visible && old!=fresh) {
            uint64_t a=qp_answers(r,old,f.fields), b=qp_answers(r,fresh,f.fields);
            if (a!=b) changes[f.corrections++]=(QpRevision){i,row->after,{lane,a&~b,b&~a}};
        }
    }
    if (!status) {
        /* Build the replacement view without changing the accepted state. */
        QpRow *view=m->count ? malloc(m->count*sizeof *view) : NULL;
        if (m->count && !view) status=QW_ENOMEM;
        else {
            for (uint32_t i=0; i<m->count; i++) {
                view[i]=m->view[i];
                if (view[i].lane==lane) view[i].tuples=qp_answers(r,fresh,f.fields);
            }
            f.revised=changes;
            status=publish(m,f,view,m->count,out);
            if (status) free(view);
        }
    }
    if (status) { free(changes); free(replacement.data); return status; }
    m->retro=changes;
    qp_replace(m->history,step,replacement);
    m->live[lane]=fresh;
    return QW_OK;
}
