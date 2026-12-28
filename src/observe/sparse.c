#include "observe/monitor.h"
#include "observe/recovery.h"
#include <stdlib.h>
#include <string.h>

/* With a total deterministic table, every lane with the same old
 * state and command has the same successor, including hidden bits.
 * Store one such state and an ordered exception list. A change of the
 * common command does not require touching the other lanes. */
typedef struct { uint32_t lane; uint8_t state, command; } Entry;
struct QpSparse {
    unsigned common, count, capacity;
    Entry entries[];
};

bool qp_shareable(const QiRelation *r)
{
    return r->independent_lanes && r->lanes>=64 && r->total && r->deterministic &&
        !r->edits && !r->readings && !r->authority && !r->fidelity && !(r->prior&(r->prior-1));
}

QpSparse *qp_sparse_new(const QiRelation *r)
{
    QpSparse *v=calloc(1,sizeof *v);
    if (v) v->common=__builtin_ctzll(r->prior);
    return v;
}

size_t qp_sparse_bytes(const QpSparse *v)
{
    return v ? sizeof *v+v->capacity*sizeof(Entry) : 0;
}

QpSparse *qp_sparse_copy(const QpSparse *v)
{
    size_t bytes=qp_sparse_bytes(v);
    QpSparse *copy=malloc(bytes);
    return copy ? memcpy(copy,v,bytes) : NULL;
}

uint64_t qp_sparse_state(const QpSparse *v, unsigned lane)
{
    unsigned lo=0, hi=v->count;
    while (lo<hi) {
        unsigned mid=lo+(hi-lo)/2;
        if (v->entries[mid].lane<lane) lo=mid+1;
        else hi=mid;
    }
    return qp_bit(lo<v->count && v->entries[lo].lane==lane ? v->entries[lo].state : v->common);
}

bool qp_can_share(const QpMonitor *m, const QpInput *in)
{
    if (!m->sparse && (m->history->steps || !qp_shareable(m->law))) return false;
    unsigned count=m->sparse ? m->sparse->count : 0;
    /* Dense packets are cheaper to apply directly. A missing bit
     * requires the joint state set, even on a deterministic table. */
    if (count+in->count>m->law->lanes/4 || !qp_complete(m->law,in->base)) return false;
    for (unsigned i=0; i<in->count; i++) if (!qp_complete(m->law,in->overrides[i].data)) return false;
    return true;
}

typedef struct { const QiRelation *r; QpSparse *next; } Task;

static QwStatus update(void *arg, unsigned rank, unsigned begin, unsigned end, QpFrame *cost)
{
    (void)rank;
    const Task *task=arg;
    for (unsigned i=begin; i<end; i++) {
        Entry *e=&task->next->entries[i];
        e->state=__builtin_ctzll(task->r->next[e->state][e->command]);
    }
    cost->work+=end-begin;
    return QW_OK;
}

static uint64_t answer(const QpMonitor *m, unsigned state)
{
    return qp_bit(m->law->value[state]&m->frame.fields);
}

/* Stable common answer, full demand, no downstream rules. The union
 * of old exceptions and input patches encloses every possible change.
 * Keep entries that rejoined the common state until delivery finishes. */
static QwStatus patch(QpMonitor *m, const QpSparse *v, QpFrame f, const QpFrame **out)
{
    if (!f.revision) return QW_ETIME;
    f.count=0;
    uint64_t start=m->opt.measure ? qp_now_ns() : 0;
    QpDelta *changes=v->count ? malloc(v->count*sizeof *changes) : NULL;
    if (v->count && !changes) return QW_ENOMEM;
    for (unsigned i=0; i<v->count; i++) {
        unsigned lane=v->entries[i].lane;
        uint64_t before=m->view[lane].tuples, after=answer(m,v->entries[i].state);
        if (before!=after) changes[f.count++]=(QpDelta){lane,before,after};
    }
    for (unsigned i=0; i<f.count; i++) m->view[changes[i].lane].tuples=changes[i].add;
    free(m->delta);
    m->delta=changes;
    m->delta_cap=v->count;
    f.changes=changes;
    if (!f.partitions) f.partitions=1;
    if (start) f.delivery_ns=qp_now_ns()-start;
    m->frame=f;
    *out=&m->frame;
    return QW_OK;
}

static QwStatus deliver(QpMonitor *m, const QpSparse *next, unsigned common, QpFrame f, const QpFrame **out)
{
    if (!m->relations && m->count==m->law->lanes && answer(m,common)==answer(m,next->common))
        return patch(m,next,f,out);
    QpRow *view=m->count ? malloc(m->count*sizeof *view) : NULL;
    if (m->count && !view) return QW_ENOMEM;
    for (unsigned i=0,j=0; i<m->count; i++) {
        unsigned lane=m->view[i].lane;
        while (j<next->count && next->entries[j].lane<lane) j++;
        unsigned x=j<next->count && next->entries[j].lane==lane ? next->entries[j].state : next->common;
        view[i]=(QpRow){lane,answer(m,x)};
    }
    QwStatus st=qp_publish(m,f,view,m->count,out);
    if (st) free(view);
    return st;
}

QwStatus qp_sparse_step(QpMonitor *m, const QpInput *in, QpFrame f, const QpFrame **out)
{
    const QpSparse *old=m->sparse;
    unsigned count=old ? old->count : 0, common=old ? old->common : (unsigned)__builtin_ctzll(m->law->prior);
    unsigned capacity=count+in->count;
    QpSparse *next=malloc(sizeof *next+capacity*sizeof(Entry));
    if (!next) return QW_ENOMEM;
    *next=(QpSparse){.capacity=capacity,.common=__builtin_ctzll(m->law->next[common][in->base.command.value])};
    f.work++;
    if (!m->opt.promotion_limit || qp_reserve(m->law)<=m->opt.promotion_limit) f.reason="shared state";
    for (unsigned i=0,j=0; i<count || j<in->count;) {
        unsigned a=i<count ? old->entries[i].lane : UINT32_MAX;
        unsigned b=j<in->count ? in->overrides[j].lane : UINT32_MAX;
        unsigned x=i<count && a<=b ? old->entries[i++].state : common;
        unsigned u=b<=a ? in->overrides[j++].data.command.value : in->base.command.value;
        next->entries[next->count++]=(Entry){a<b ? a : b,x,u};
    }
    Task task={m->law,next};
    QwStatus st=qp_parallel(m,next->count,1,update,&task,&f);
    if (!st) st=deliver(m,next,common,f,out);
    if (st) { free(next); return st; }
    unsigned kept=0;
    for (unsigned i=0; i<next->count; i++)
        if (next->entries[i].state!=next->common) next->entries[kept++]=next->entries[i];
    next->count=kept;
    free(m->sparse);
    m->sparse=next;
    return QW_OK;
}
