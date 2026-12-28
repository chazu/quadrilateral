#include "observe/monitor.h"
#include "observe/facts.h"
#include "quad/fidelity.h"
#include "observe/recovery.h"
#include <stdlib.h>
#include <string.h>

struct QpReplica {
    const QiRelation *r;
    QrelStore *relations;
    uint64_t id, revision, step, lineage;
    int64_t time;
    unsigned fields;
    uint64_t tuples[];
};

QpReplica *qp_replica(const QiRelation *r, uint64_t id)
{
    if (!r || !id || r->lanes > QP_LANES) return NULL;
    QpReplica *v = calloc(1,sizeof *v + r->lanes*sizeof *v->tuples);
    if (v && r->relations && !(v->relations=qrel_new(r->relations))) { free(v); return NULL; }
    if (v) { v->r=r; v->id=id; v->lineage=1; v->fields=qp_fields(r); }
    return v;
}

void qp_release(QpReplica *v) { if (v) qrel_free(v->relations); free(v); }

int64_t qp_support(const QpReplica *v, uint32_t table, uint32_t key)
{
    return v ? qrel_support(v->relations,table,key) : 0;
}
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
    if (f->previous != v->revision || f->revision != v->revision+1 || f->time < 0 ||
        f->lineage != v->lineage + f->restart || (!f->restart &&
        (f->time < v->time || (v->revision && f->step != v->step + (f->time > v->time))))) return QW_ETIME;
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
    QwStatus checked=qrel_validate(v->relations,&f->relations,false);
    if (checked) return checked;
    qrel_accept(v->relations,&f->relations,false);
    for (uint32_t i=0; i<f->count; i++) {
        const QpDelta *d=&f->changes[i];
        v->tuples[d->lane] = (v->tuples[d->lane] & ~d->remove) | d->add;
    }
    v->revision=f->revision;
    v->lineage=f->lineage;
    v->fields=f->fields;
    v->time=f->time;
    v->step=f->step;
    return QW_OK;
}

const char *qp_policy_name(QpPolicy policy)
{
    static const char *const names[]={"continuous","incremental","deferred","auto","composed","fidelity"};
    return (unsigned)policy <= QP_FIDELITY ? names[policy] : "invalid";
}

QpStorage qp_storage(const QpMonitor *m)
{
    size_t n=m->law->lanes;
    return (QpStorage){
        .workers=qp_team_bytes(m->team), .thread_stacks=qp_team_stacks(m->team),
        .live=(m->live ? n*sizeof *m->live : 0)+(m->stable ? n : 0)+qp_sparse_bytes(m->sparse)+qp_groups_bytes(m->groups)+qp_detail_bytes(m->detail),
        .evidence=qp_history_bytes(m->history),
        .validation=m->anchor ? n*sizeof *m->anchor : 0,
        .view=m->count*sizeof *m->view+qrel_bytes(m->relations),
        .delivery=m->frame.relations.count*sizeof(QrelChange)+m->delta_cap*sizeof *m->delta + m->retro_cap*sizeof *m->retro
    };
}

size_t qp_memory(const QpMonitor *m)
{
    if (!m) return 0;
    QpStorage s=qp_storage(m);
    return sizeof *m+s.workers+s.live+s.evidence+s.validation+s.view+s.delivery;
}

static bool eligible(const QiRelation *r)
{
    return !r->edits && r->recovery.observer && r->recovery.predictive <= r->history;
}

uint64_t qp_reserve(const QiRelation *r)
{
    if (!r || !eligible(r)) return UINT64_MAX;
    if (!r->recovery.predictive) return 0;
    /* A clipped complete suffix can reject some candidate starts.
     * An incomplete prefix instead uses the declared prior, but may
     * visit every command. Cover both cases before discarding detail. */
    uint64_t states=UINT64_C(1)<<r->registers;
    uint64_t starts=r->total && !r->readings ? 1 : r->recovery.beliefs;
    uint64_t suffix=starts*states*r->recovery.predictive;
    uint64_t prefix=states*(1u<<r->commands)*r->history;
    return (suffix>prefix ? suffix : prefix)*r->lanes;
}

QwStatus qp_open_with(const QIr *ir, uint64_t id, const QpOptions *opt, QpMonitor **out)
{
    if (!out) return QW_ENAME;
    *out=NULL;
    QpOptions options=opt ? *opt : (QpOptions){0};
    const QiRelation *r=ir ? ir->relation : NULL;
    if (!r || !id || (unsigned)options.policy>QP_FIDELITY || options.workers>QP_WORKERS) return QW_ETYPE;
    if (!(r->prior & r->legal)) return QW_ECONTRADICTION;
    bool can_replay=eligible(r) && (!options.promotion_limit || qp_reserve(r)<=options.promotion_limit);
    if (options.policy==QP_DEFERRED && !can_replay) return QW_EINAPPLICABLE;
    bool cold=(options.policy==QP_AUTO || options.policy==QP_DEFERRED) && can_replay;
    QpMonitor *m=calloc(1,sizeof *m);
    if (!m) return QW_ENOMEM;
    m->ir=ir;
    m->law=r;
    m->opt=options;
    if (options.workers>1 && !qp_serial_reason(ir))
        m->team=qp_team_new(options.workers<r->lanes ? options.workers : r->lanes);
    m->relations=qrel_new(r->relations);
    if (r->relations && !m->relations) { qp_close(m); return QW_ENOMEM; }
    m->history=qp_history_new(r);
    if (!m->history) { qp_close(m); return QW_ENOMEM; }
    if (options.policy==QP_FIDELITY || (options.policy==QP_AUTO && r->fidelity &&
        !r->fidelity->fallback && !r->edits)) {
        QwStatus st=qp_detail_open(m);
        if (st) { qp_close(m); return st; }
    } else if (options.policy==QP_COMPOSED && r->composition && !r->composition->joint_reason && !r->edits) {
        m->groups=qp_groups_new(r);
        if (!m->groups) { qp_close(m); return QW_ENOMEM; }
    } else if (!cold && (options.policy==QP_INCREMENTAL || options.policy==QP_AUTO) && qp_shareable(r)) {
        m->sparse=qp_sparse_new(r);
        if (!m->sparse) { qp_close(m); return QW_ENOMEM; }
    } else if (!cold) {
        m->live=malloc(r->lanes*sizeof *m->live);
        if (!m->live) { qp_close(m); return QW_ENOMEM; }
        for (unsigned i=0; i<r->lanes; i++) m->live[i]=r->prior & r->legal;
    }
    if (r->edits) {
        m->anchor=malloc(r->lanes*sizeof *m->anchor);
        if (!m->anchor) { qp_close(m); return QW_ENOMEM; }
        memcpy(m->anchor,m->live,r->lanes*sizeof *m->anchor);
    }
    QpPolicy initial=m->detail ? QP_FIDELITY : m->groups ? QP_COMPOSED : cold ? QP_DEFERRED :
        m->sparse || options.policy==QP_INCREMENTAL ? QP_INCREMENTAL : QP_CONTINUOUS;
    m->frame=(QpFrame){.lineage=1, .subscription=id, .fields=qp_fields(r), .policy=initial};
    *out=m;
    return QW_OK;
}

QpMonitor *qp_open(const QIr *ir, uint64_t id)
{
    QpMonitor *m=NULL;
    qp_open_with(ir,id,NULL,&m);
    return m;
}

void qp_close(QpMonitor *m)
{
    if (!m) return;
    qp_team_free(m->team);
    free(m->sparse);
    qp_detail_close(m->detail);
    qrel_free(m->relations);
    qrel_dispose(&m->frame.relations);
    qp_history_free(m->history);
    qp_groups_free(m->groups);
    free(m->anchor);
    free(m->stable);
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

/* A complete suffix synchronizes the proved projection, but the
 * original seed may reject it. Try reachable prefixes until one fits.
 * A caller asking for physical state must check uniqueness instead. */
static uint64_t recover(const QpMonitor *m, uint32_t lane, uint32_t depth, bool exact,
                        QpFrame *f)
{
    const QiRelation *r=m->law;
    const QpHistory *h=m->history;
    const QpAutomaton *a=r->recovery.observer;
    bool prefix=h->used==h->steps;
    uint32_t n=h->used;
    if (!exact && m->complete>=depth && n>depth) n=depth;
    bool seed=prefix && n==h->used;
    if (!seed && !a) return 0;
    uint64_t accepted=0;
    uint32_t candidates=seed ? 1 : a->n;
    if (f) f->restored++;
    for (unsigned i=1; i<=candidates; i++) {
        uint64_t states=seed ? r->prior & r->legal : a->sets[i];
        for (uint64_t j=h->steps-n+1; j<=h->steps && states; j++) {
            const QpRecord *row=qp_row(h,j);
            states=qp_image(r,states,qp_decode(r,row,lane),f ? &f->work : NULL);
        }
        if (states) {
            if (!exact) return states;
            if (accepted && states!=accepted) return 0;
            accepted=states;
        }
    }
    return accepted;
}

QwStatus qp_state(const QpMonitor *m, uint32_t lane, uint64_t *states)
{
    if (!m || !states || lane>=m->law->lanes) return QW_ENAME;
    if (m->detail) return qp_detail_state(m,lane,states);
    if (m->sparse) { *states=qp_sparse_state(m->sparse,lane); return QW_OK; }
    if (m->groups && m->law->composition->retained==(1u<<m->law->registers)-1) {
        *states=qp_bit(qp_group_value(m,lane,qp_fields(m->law),NULL));
        return QW_OK;
    }
    uint64_t value=m->live && !m->projected ? m->live[lane] : recover(m,lane,0,true,NULL);
    if (!value) return QW_EINAPPLICABLE;
    *states=value;
    return QW_OK;
}

static QpFrame next_frame(const QpMonitor *m)
{
    return (QpFrame){.lineage=m->frame.lineage,.policy=m->frame.policy,.reason="selection",.subscription=m->frame.subscription, .previous=m->frame.revision,
        .revision=m->frame.revision+1, .step=m->history->steps, .time=m->history->now,
        .old_fields=m->frame.fields, .fields=m->frame.fields};
}

/* Merge ordered row sets into a single revision without exposing an
 * intermediate state to the consumer. Each lane appears at most once. */
QwStatus qp_publish(QpMonitor *m, QpFrame f, QpRow *view, uint32_t n, const QpFrame **out)
{
    if (!f.revision) return QW_ETIME;
    if (!f.partitions) f.partitions=1;
    uint64_t start=m->opt.measure ? qp_now_ns() : 0;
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
    f.changes=delta;
    if (start) f.delivery_ns=qp_now_ns()-start;
    bool advance=!f.restart && f.step>m->frame.step;
    QwStatus st;
    if (m->relations && m->team && !m->restart)
        st=qrel_parallel(m,view,n,advance,&f);
    else {
        start=m->opt.measure && m->relations ? qp_now_ns() : 0;
        st=m->restart ? qrel_difference(m->restart,m->relations,&f.relations) :
            qrel_project(m->relations,view,n,f.fields,advance,&f.relations);
        if (start) f.rules_ns=qp_now_ns()-start;
    }
    if (st) { free(delta); return st; }
    qrel_accept(m->relations,&f.relations,false);
    qrel_dispose(&m->frame.relations);
    free(m->view);
    free(m->delta);
    free(m->retro);
    m->retro=NULL;
    m->retro_cap=0;
    m->delta_cap=cap;
    m->view=view;
    m->count=n;
    m->delta=delta;
    m->frame=f;
    *out=&m->frame;
    return QW_OK;
}

typedef struct {
    const QpMonitor *m;
    const QpSelection *selection;
    QpRow *view;
} SelectTask;

static QwStatus select_range(void *arg, unsigned rank, unsigned begin, unsigned end, QpFrame *cost)
{
    (void)rank;
    SelectTask *task=arg;
    const QpMonitor *m=task->m;
    const QpSelection *v=task->selection;
    for (unsigned i=begin; i<end; i++) {
        unsigned lane=v->all ? i : v->lanes[i];
        uint64_t states=m->groups ? qp_bit(qp_group_value(m,lane,v->fields,cost)) :
            m->sparse ? qp_sparse_state(m->sparse,lane) : m->live ? m->live[lane] : recover(m,lane,m->law->recovery.fields[v->fields],false,cost);
        if (!states) return QW_ESNAPSHOT;
        task->view[i]=(QpRow){lane,qp_answers(m->law,states,v->fields)};
    }
    return QW_OK;
}

QwStatus qp_select(QpMonitor *m, const QpSelection *v, const QpFrame **out)
{
    if (!m || !v || !out || (v->fields & ~qp_fields(m->law)) || (v->all && v->count) ||
        (v->count && !v->lanes) || v->count>m->law->lanes) return QW_ETYPE;
    for (unsigned i=0; i<v->count; i++)
        if (v->lanes[i]>=m->law->lanes || (i && v->lanes[i]<=v->lanes[i-1])) return QW_ENAME;
    if (m->detail) return qp_detail_select(m,v,QI_NONE,out);
    QpFrame f=next_frame(m);
    f.fields=v->fields;
    unsigned count=v->all ? m->law->lanes : v->count;
    QpRow *fresh=count ? malloc(count*sizeof *fresh) : NULL;
    if (count && !fresh) return QW_ENOMEM;
    SelectTask task={m,v,fresh};
    QwStatus st=qp_parallel(m,count,1,select_range,&task,&f);
    if (!st) st=qp_publish(m,f,fresh,count,out);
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
    QwStatus st=qp_publish(m,f,fresh,m->count,out);
    if (st) free(fresh);
    return st;
}

static bool same_evidence(QpEvidence a, QpEvidence b);

static unsigned complete_suffix(const QpMonitor *m, const QpInput *in)
{
    if (in->count<m->law->lanes && !qp_complete(m->law,in->base)) return 0;
    for (unsigned i=0; i<in->count; i++)
        if (!qp_complete(m->law,in->overrides[i].data)) return 0;
    return m->complete<m->history->capacity ? m->complete+1 : m->complete;
}

static QpPolicy policy(const QpMonitor *m, unsigned complete, QpFrame *f)
{
    const QiRelation *r=m->law;
    unsigned h=r->recovery.predictive;
    QpPolicy requested=m->opt.policy;
    if (requested==QP_COMPOSED) {
        const char *why=r->composition ? r->composition->joint_reason : "unavailable";
        f->reason=why ? why : r->edits ? "editable" : "omitted command";
        return QP_CONTINUOUS;
    }
    if (requested==QP_CONTINUOUS || requested==QP_INCREMENTAL) {
        f->reason="fixed";
        return requested;
    }
    bool prefix=m->history->steps<r->history;
    if (!eligible(r)) f->reason=r->edits ? "editable" : !r->recovery.observer ? "unproved" :
        h==QP_PERSISTENT ? "persistent" : "capacity";
    else if (!prefix && complete<h) f->reason="incomplete-suffix";
    else if (requested==QP_AUTO && m->opt.promotion_limit &&
             qp_reserve(r)>m->opt.promotion_limit) f->reason="promotion-budget";
    else if (requested==QP_AUTO && (uint64_t)(h+1)*m->count>=r->lanes) f->reason="broad-demand";
    else { f->reason=complete<h ? "prior" : "certified"; return QP_DEFERRED; }
    return QP_INCREMENTAL;
}

static uint64_t advance_lane(const QpMonitor *m, unsigned lane, QpEvidence data, QpFrame *f)
{
    uint64_t old=m->groups ? qp_bit(qp_group_value(m,lane,qp_fields(m->law),f)) :
        m->sparse ? qp_sparse_state(m->sparse,lane) : m->live ? m->live[lane] : recover(m,lane,m->law->recovery.predictive,false,f);
    return qp_image(m->law,old,data,&f->work);
}

typedef struct {
    const QpMonitor *m;
    const QpRecord *record;
    QpRow *view;
} ReplayTask;

static QwStatus replay_range(void *arg, unsigned rank, unsigned begin, unsigned end, QpFrame *cost)
{
    (void)rank;
    const ReplayTask *task=arg;
    const QpMonitor *m=task->m;
    for (unsigned i=begin; i<end; i++) {
        unsigned lane=task->view ? m->view[i].lane : i;
        uint64_t after=advance_lane(m,lane,qp_decode(m->law,task->record,lane),cost);
        if (!after) return QW_ECONTRADICTION;
        if (!task->view) cost->validations++;
        else task->view[i]=(QpRow){lane,qp_answers(m->law,after,m->frame.fields)};
    }
    return QW_OK;
}

static QwStatus cold_step(QpMonitor *m, const QpRecord *row, QpFrame f, const QpFrame **out)
{
    const QiRelation *r=m->law;
    if (!r->total || r->readings) {
        bool shared=!row->count;
        for (unsigned i=0; shared && i<m->history->used; i++) shared=!m->history->rows[i].count;
        /* A shared retained suffix permits a single validation only
         * when the certificate covers it, or it starts at the prior. */
        shared &= m->history->used==m->history->steps || m->complete>=r->recovery.predictive;
        ReplayTask validation={m,row,NULL};
        QwStatus st=qp_parallel(m,shared ? 1 : r->lanes,1,replay_range,&validation,&f);
        if (st) return st;
    }
    QpRow *view=m->count ? malloc(m->count*sizeof *view) : NULL;
    if (m->count && !view) return QW_ENOMEM;
    ReplayTask task={m,row,view};
    QwStatus status=qp_parallel(m,m->count,1,replay_range,&task,&f);
    if (!status) status=qp_publish(m,f,view,m->count,out);
    if (status) free(view);
    return status;
}

typedef struct {
    const QpMonitor *m;
    const QpInput *input;
    uint64_t *states;
    uint8_t *stable;
    bool reuse;
} AdvanceTask;

static QwStatus advance_range(void *arg, unsigned rank, unsigned begin, unsigned end, QpFrame *cost)
{
    (void)rank;
    const AdvanceTask *task=arg;
    const QpMonitor *m=task->m;
    const QpInput *in=task->input;
    bool reuse=task->reuse && task->stable && m->stable && m->live;
    unsigned j=0, hi=in->count;
    while (j<hi) {
        unsigned mid=j+(hi-j)/2;
        if (in->overrides[mid].lane<begin) j=mid+1;
        else hi=mid;
    }
    for (unsigned i=begin; i<end; i++) {
        bool patch=j<in->count && in->overrides[j].lane==i;
        QpEvidence e=patch ? in->overrides[j++].data : in->base;
        if (!patch && reuse && m->stable[i]) {
            task->states[i]=m->live[i];
            task->stable[i]=1;
        } else {
            uint64_t next=advance_lane(m,i,e,cost);
            if (!next) return QW_ECONTRADICTION;
            task->states[i]=next;
            if (task->stable && !patch && m->live && next==m->live[i]) task->stable[i]=1;
        }
    }
    return QW_OK;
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
    unsigned complete=complete_suffix(m,in);
    if (m->detail) {
        bool known=in->count==r->lanes || qp_complete(r,in->base);
        for (unsigned i=0; known && i<in->count; i++) known=qp_complete(r,in->overrides[i].data);
        if (!known && m->opt.policy==QP_AUTO && !qp_world(m)) {
            /* A missing command can introduce a genuine branch. Promote
             * before applying it. Keep every alternative from that point. */
            uint64_t *states=malloc(r->lanes*sizeof *states);
            if (!states) { free(row.data); return QW_ENOMEM; }
            for (unsigned i=0; !st && i<r->lanes; i++) {
                st=qp_detail_state(m,i,&states[i]);
                if (!st) states[i]=qp_image(r,states[i],qp_decode(r,&row,i),&f.work);
            }
            f.policy=QP_CONTINUOUS;
            f.reason="uncertain command";
            f.promoted=r->lanes;
            if (!st) st=from_states(m,f,states,out);
            if (st) { free(row.data); free(states); return st; }
            qp_detail_close(m->detail);
            m->detail=NULL;
            m->live=states;
            qp_accept(m->history,row);
            m->complete=complete;
            return QW_OK;
        }
        st=qp_detail_step(m,&row,f,out);
        if (st) { free(row.data); return st; }
        qp_accept(m->history,row);
        m->complete=complete;
        return QW_OK;
    }
    if (m->groups) {
        bool known=in->count==r->lanes || qp_complete(r,in->base);
        for (unsigned i=0; known && i<in->count; i++) known=qp_complete(r,in->overrides[i].data);
        if (known) {
            st=qp_group_step(m,&row,f,out);
            if (st) { free(row.data); return st; }
            qp_accept(m->history,row);
            m->complete=complete;
            return QW_OK;
        }
    }
    f.policy=policy(m,complete,&f);
    if (f.policy==QP_INCREMENTAL && qp_can_share(m,in)) {
        st=qp_sparse_step(m,in,f,out);
        if (st) { free(row.data); return st; }
        m->complete=complete;
        qp_accept(m->history,row);
        return QW_OK;
    }
    uint64_t *next=NULL;
    uint8_t *stable=NULL;
    bool projected=m->projected;
    if (f.policy==QP_DEFERRED) {
        st=cold_step(m,&row,f,out);
        if (f.step>m->history->capacity) projected=true;
    } else {
        next=malloc(r->lanes*sizeof *next);
        if (f.policy==QP_INCREMENTAL) stable=calloc(r->lanes,1);
        if (!next || (f.policy==QP_INCREMENTAL && !stable)) st=QW_ENOMEM;
        if (!m->live) { f.promoted=r->lanes; projected=!m->sparse; }
        AdvanceTask task={m,in,next,stable,stable && m->stable && same_evidence(m->previous,in->base)};
        if (!st) st=qp_parallel(m,r->lanes,1,advance_range,&task,&f);
        if (!st) st=from_states(m,f,next,out);
    }
    if (st) {
        free(row.data);
        free(next);
        free(stable);
        return st;
    }
    if (m->anchor && m->history->used==m->history->capacity) {
        const QpRecord *expired=qp_row(m->history,qp_first(m->history));
        for (uint32_t i=0; i<r->lanes; i++)
            m->anchor[i]=qp_image(r,m->anchor[i],qp_decode(r,expired,i),&m->frame.work);
    }
    qp_accept(m->history,row);
    m->complete=complete;
    qp_groups_free(m->groups);
    m->groups=NULL;
    m->projected=projected;
    m->previous=in->base;
    free(m->sparse);
    m->sparse=NULL;
    free(m->live);
    free(m->stable);
    m->live=next;
    m->stable=stable;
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
            status=qp_publish(m,f,view,m->count,out);
            if (status) free(view);
        }
    }
    if (status) { free(changes); free(replacement.data); return status; }
    m->retro=changes;
    m->retro_cap=changes ? last-step+1 : 0;
    m->frame.reason="correction";
    if (m->stable) m->stable[lane]=0;
    qp_replace(m->history,step,replacement);
    m->live[lane]=fresh;
    return QW_OK;
}
