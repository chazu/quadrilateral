#include "quad/fidelity.h"
#include "observe/monitor.h"
#include "observe/recovery.h"
#include "batch.h"
#include <stdlib.h>
#include <string.h>

struct QpDetail {
    const QiRepresentation *rep;
    QWorld *w;
    size_t size;
    uint8_t data[];
};

const QWorld *qp_world(const QpMonitor *m)
{
    return m && m->detail ? m->detail->w : NULL;
}

const QiRepresentation *qp_active(const QpMonitor *m)
{
    return m && m->detail ? m->detail->rep : NULL;
}

size_t qp_detail_bytes(const QpDetail *d) { return d ? d->size : 0; }

void qp_detail_close(QpDetail *d)
{
    if (!d) return;
    qw_free(d->w);
    free(d);
}

static QpDetail *allocate(const QpMonitor *m, const QiRepresentation *rep)
{
    size_t size=sizeof(QpDetail)+(m->law->lanes*rep->proof.width+7)/8;
    QpDetail *d=calloc(1,size);
    if (d) { d->rep=rep; d->size=size; }
    return d;
}

/* No dormant copy of the dropped coordinates. Compute offsets in the
 * packed vector from the canonical register order. */
static unsigned read_code(const QpDetail *d, uint32_t lane)
{
    unsigned offset=lane*d->rep->proof.width, value=0, mask=d->rep->proof.keep;
    while (mask) {
        unsigned j=__builtin_ctz(mask);
        value|=((d->data[offset/8]>>(offset%8))&1)<<j;
        mask&=mask-1;
        offset++;
    }
    return value;
}

static void write_code(QpDetail *d, uint32_t lane, unsigned x)
{
    unsigned offset=lane*d->rep->proof.width, mask=d->rep->proof.keep;
    while (mask) {
        unsigned j=__builtin_ctz(mask);
        d->data[offset/8]|=((x>>j)&1)<<(offset%8);
        mask&=mask-1;
        offset++;
    }
}

static QwStatus clone_world(const QpMonitor *m, QpDetail *dst, const QpDetail *src)
{
    if (!dst->rep->model) return QW_OK;
    QwStatus st=qi_instantiate(m->ir,m->opt.seed,m->opt.world_options,&dst->w,NULL);
    if (!st && !qw_isolated(dst->w)) st=QW_EKERNEL;
    if (!st && src) st=qw_stage_world(src->w,dst->w);
    return st;
}

QwStatus qp_detail_copy(const QpMonitor *m, const QpDetail *src, QpDetail **out)
{
    *out=NULL;
    QpDetail *next=allocate(m,src->rep);
    if (!next) return QW_ENOMEM;
    memcpy(next->data,src->data,src->size-sizeof *src);
    QwStatus st=clone_world(m,next,src);
    if (st) qp_detail_close(next);
    else *out=next;
    return st;
}

static bool conserved(const QIr *ir, const QWorld *a, const QWorld *b)
{
    for (unsigned k=0; k<ir->nkinds; k++) if (ir->kinds[k].conserved) {
        __int128 delta=0;
        for (unsigned i=0; i<ir->ncells; i++) if (ir->cells[i].stock && ir->cells[i].kind==k) {
            delta+=qn_base(qw_network(a),i).lo;
            delta-=qn_base(qw_network(b),i).lo;
        }
        if (delta) return false;
    }
    return true;
}

static QwStatus map_world(const QpMonitor *m, QpDetail *dst, const QpDetail *src, int64_t at)
{
    if (!dst->rep->model) return QW_OK;
    const QiFidelity *s=m->law->fidelity;
    QwStatus st=clone_world(m,dst,src);
    if (st) return st;
    QWorld *w=dst->w;
    bool change=src && src->rep!=dst->rep;
    if (change) {
        st=qi_switch(m->ir,w,m->ir->phens[s->owner].name,dst->rep->model);
        if (st) return st;
        if (!conserved(m->ir,src->w,w)) return QW_ESTOCK;
    }
    if (at>qw_now(w) && (st=qw_run(w,at))) return st;
    QnCell cells[2*QP_REGISTERS];
    uint64_t masks[2*QP_REGISTERS];
    unsigned n=0,key=read_code(dst,0);
    for (unsigned i=0; i<m->law->registers; i++) {
        if (change && src->rep->cells[i]!=QI_NONE) {
            cells[n]=src->rep->cells[i];
            masks[n++]=3;
        }
        if (dst->rep->cells[i]!=QI_NONE) {
            cells[n]=dst->rep->cells[i];
            masks[n++]=1u<<((key>>i)&1);
        }
    }
    if (n && (st=qw_stage_sets(w,cells,masks,n))) return st;
    if ((st=qw_run(w,at))) return st;
    const char *model=qw_active_model(w,s->owner);
    if (!model || strcmp(model,dst->rep->model)) return QW_ECONDITION;
    for (unsigned i=0; i<n; i++)
        if (qn_get_set(qw_network(w),cells[i])!=masks[i]) return QW_ECONTRADICTION;
    return QW_OK;
}

QwStatus qp_detail_open(QpMonitor *m)
{
    const QiFidelity *s=m->law->fidelity;
    if (!s || s->fallback || m->law->edits) return QW_EINAPPLICABLE;
    QpDetail *d=allocate(m,s->items+s->full);
    if (!d) return QW_ENOMEM;
    for (uint32_t i=0; i<m->law->lanes; i++) write_code(d,i,__builtin_ctzll(m->law->prior));
    QwStatus st=map_world(m,d,NULL,0);
    if (st) qp_detail_close(d);
    else m->detail=d;
    return st;
}

typedef struct { uint64_t image; uint8_t word[QP_HISTORY]; } Memo;

static QwStatus restore(const QpMonitor *m, uint32_t lane, unsigned *state, Memo *memo, QpFrame *frame)
{
    const QiRelation *r=m->law;
    const QpCertificate *proof=&m->detail->rep->proof;
    unsigned code=read_code(m->detail,lane);
    if (!proof->depth) { *state=code; return QW_OK; }
    uint64_t steps=m->history->steps;
    unsigned n=steps<proof->depth ? (unsigned)steps : proof->depth;
    if (n>m->history->used) return QW_EINAPPLICABLE;
    uint8_t word[QP_HISTORY];
    for (unsigned i=0; i<n; i++) {
        const QpRecord *row=qp_row(m->history,steps-n+i+1);
        QpEvidence e=qp_decode(r,row,lane);
        if (!qp_complete(r,e)) return QW_EINAPPLICABLE;
        word[i]=e.command.value;
    }
    uint64_t possible;
    if (memo && memo->image && !memcmp(word,memo->word,n)) possible=memo->image;
    else {
        possible=steps<=n ? r->prior : qp_universe(r);
        for (unsigned i=0; i<n; i++) {
            uint64_t after=0;
            while (possible) {
                after|=r->next[qp_first_bit(&possible)][word[i]];
                if (frame) frame->map_work++;
            }
            possible=after;
        }
        if (memo) { memo->image=possible; memcpy(memo->word,word,n); }
    }
    unsigned count=0;
    while (possible) {
        unsigned x=qp_first_bit(&possible);
        if ((x&proof->keep)==code) { *state=x; count++; }
    }
    if (count!=1) return QW_ESNAPSHOT;
    if (frame) frame->restored++;
    return QW_OK;
}

QwStatus qp_detail_state(const QpMonitor *m, uint32_t lane, uint64_t *state)
{
    unsigned x;
    QwStatus st=restore(m,lane,&x,NULL,NULL);
    if (!st) *state=qp_bit(x);
    return st;
}

static bool active_guard(const QiRelation *r, const QpDetail *d)
{
    if (d->rep->guard==QI_NONE) return true;
    for (uint32_t i=0; i<r->lanes; i++)
        if (!(r->value[read_code(d,i)] & (1u<<d->rep->guard))) return false;
    return true;
}

static QwStatus convert(const QpMonitor *m, const QiRepresentation *target, QpDetail **out, QpFrame *f)
{
    const QpDetail *old=m->detail;
    QpDetail *next=allocate(m,target);
    if (!next) return QW_ENOMEM;
    f->switch_bytes=old->size+next->size+qp_history_bytes(m->history);
    bool reconstruct=(target->proof.keep & ~old->rep->proof.keep)!=0;
    Memo memo={0};
    QwStatus st=QW_OK;
    for (unsigned lane=0; lane<m->law->lanes; lane++) {
        unsigned x=read_code(old,lane);
        if (reconstruct && (st=restore(m,lane,&x,&memo,f))) break;
        write_code(next,lane,x);
        f->map_work++;
    }
    if (reconstruct) f->promoted=m->law->lanes;
    if (!st && !active_guard(m->law,next)) st=QW_EINAPPLICABLE;
    if (!st) st=map_world(m,next,old,m->frame.time);
    if (st) qp_detail_close(next);
    else *out=next;
    return st;
}

static QwStatus emit(QpMonitor *m, QpDetail *next, const QpSelection *v, QpFrame f, const QpFrame **out)
{
    const QiRelation *r=m->law;
    const QpDetail *d=next ? next : m->detail;
    uint32_t n=v ? (v->all ? r->lanes : v->count) : m->count;
    QpRow *rows=n ? malloc(n*sizeof *rows) : NULL;
    if (n && !rows) return QW_ENOMEM;
    f.policy=QP_FIDELITY;
    f.from=m->detail->rep->name;
    f.representation=d->rep->name;
    for (unsigned i=0; i<n; i++) {
        unsigned lane=!v ? m->view[i].lane : v->all ? i : v->lanes[i];
        if (lane>=r->lanes || (i && lane<=rows[i-1].lane)) { free(rows); return QW_ENAME; }
        unsigned key=read_code(d,lane);
        rows[i]=(QpRow){lane,qp_bit(r->value[key]&f.fields)};
    }
    f.work+=f.map_work;
    QwStatus st=qp_publish(m,f,rows,n,out);
    if (st) free(rows);
    else if (next) {
        qp_detail_close(m->detail);
        m->detail=next;
    }
    return st;
}

/* The price of a later full promotion is bounded without assuming
 * cache hits or a favorable input. Do not admit a cheaper model when
 * that future work alone would exceed the caller's budget. */
static uint64_t promotion(const QiRelation *r, const QiRepresentation *v)
{
    return (uint64_t)r->lanes*(1+(uint64_t)v->proof.depth*(1u<<r->registers));
}

static const QiRepresentation *automatic(const QpMonitor *m, unsigned need, const char **why)
{
    const QiRelation *r=m->law;
    const QiFidelity *s=r->fidelity;
    const QiRepresentation *best=s->items+s->full;
    bool limited=false;
    for (unsigned j=0; j<s->count; j++) {
        const QiRepresentation *v=s->items+j;
        if (v->proof.refused || (need&~v->proof.fields)) continue;
        if (v->guard!=QI_NONE) {
            if (!(m->detail->rep->proof.fields&(1u<<v->guard))) continue;
            bool valid=true;
            for (unsigned i=0; valid && i<r->lanes; i++)
                valid=!!(r->value[read_code(m->detail,i)]&(1u<<v->guard));
            if (!valid) continue;
        }
        if (m->opt.promotion_limit && v!=s->items+s->full && promotion(r,v)>m->opt.promotion_limit) {
            limited=true;
            continue;
        }
        if (v->cost<best->cost || (v->cost==best->cost && v->proof.width<best->proof.width)) best=v;
    }
    *why=best==s->items+s->full ? (limited ? "promotion-budget" : "detail-required") : "lowest-certified-cost";
    return best;
}

QwStatus qp_detail_select(QpMonitor *m, const QpSelection *v, uint32_t choice, const QpFrame **out)
{
    const QiFidelity *s=m->law->fidelity;
    unsigned fields=v ? v->fields : m->frame.fields;
    unsigned need=(v ? (v->all || v->count) : m->count!=0) ? fields : 0;
    const QiRepresentation *old=m->detail->rep;
    const QiRepresentation *target=choice==QI_NONE ? old : &s->items[choice];
    const char *why=choice==QI_NONE ? "selection" : "map";
    bool automatic_mode=choice==QI_NONE && m->opt.policy==QP_AUTO;
    if (automatic_mode) target=automatic(m,need,&why);
    else if (choice==QI_NONE && (need&~target->proof.fields)) target=s->items+s->full;
    if (target->proof.refused || (need & ~target->proof.fields)) return QW_EINAPPLICABLE;
    if (target!=s->items+s->full && m->opt.promotion_limit &&
        promotion(m->law,target)>m->opt.promotion_limit) return QW_EINAPPLICABLE;
    QpFrame f={.subscription=m->frame.subscription, .lineage=m->frame.lineage,
               .revision=m->frame.revision+1, .previous=m->frame.revision, .fields=fields,
               .old_fields=m->frame.fields, .time=m->frame.time, .step=m->frame.step,
               .reason=why};
    QpDetail *next=NULL;
    QwStatus st=target==old ? QW_OK : convert(m,target,&next,&f);
    if (st && automatic_mode && !(need & ~old->proof.fields) && st!=QW_ENOMEM) {
        f.reason="map-refused";
        st=QW_OK; /* the old representation still satisfies this request */
    }
    if (!st) st=emit(m,next,v,f,out);
    if (st) qp_detail_close(next);
    return st;
}

QwStatus qp_switch(QpMonitor *m, const char *name, const QpFrame **out)
{
    if (!m || !m->detail || !out) return QW_EINAPPLICABLE;
    uint32_t i=qp_representation(m->law,name);
    if (i==QI_NONE) return QW_ENAME;
    if (m->law->fidelity->items+i==m->detail->rep) return QW_EDUP;
    return qp_detail_select(m,NULL,i,out);
}

typedef struct {
    const QiRelation *law;
    const QpRecord *row;
    const QpDetail *old;
    QpDetail *next;
} PackedTask;

static QwStatus packed_range(void *arg, unsigned rank, unsigned begin, unsigned end, QpFrame *f)
{
    (void)rank;
    const PackedTask *task=arg;
    const QiRelation *r=task->law;
    for (uint32_t i=begin; i<end; i++) {
        QpEvidence e=qp_decode(r,task->row,i);
        if (!qp_complete(r,e)) return QW_EINAPPLICABLE;
        unsigned x=read_code(task->old,i);
        unsigned y=__builtin_ctzll(r->next[x][e.command.value]);
        write_code(task->next,i,y);
        f->work++;
    }
    return QW_OK;
}

QwStatus qp_detail_step(QpMonitor *m, const QpRecord *row, QpFrame f, const QpFrame **out)
{
    const QiRelation *r=m->law;
    const QpDetail *old=m->detail;
    QpDetail *promoted=NULL, *next=NULL;
    f.reason="representation";
    QwStatus st=QW_OK;
    for (;;) {
        next=allocate(m,old->rep);
        if (!next) { st=QW_ENOMEM; break; }
        /* Eight codes occupy an integral number of bytes for every
         * certified width. No two workers update the same byte. */
        PackedTask task={r,row,old,next};
        st=qp_parallel(m,r->lanes,8,packed_range,&task,&f);
        if (st || active_guard(r,next)) break;
        if (promoted || m->opt.policy!=QP_AUTO) { st=QW_EINAPPLICABLE; break; }
        qp_detail_close(next);
        next=NULL;
        st=convert(m,r->fidelity->items+r->fidelity->full,&promoted,&f);
        if (st) break;
        old=promoted;
        f.reason="guard-expired";
        f.switch_bytes+=promoted->size;
    }
    if (!st) st=map_world(m,next,old,row->after);
    if (!st) st=emit(m,next,NULL,f,out);
    if (st) qp_detail_close(next);
    qp_detail_close(promoted);
    return st;
}

QwStatus qp_detail_lineage(QpMonitor *m, const QpMonitor *previous)
{
    if (!qp_world(m)) return QW_OK;
    if (!qp_world(previous)) return QW_ESNAPSHOT;
    return qw_rebranch(m->detail->w,qp_world(previous));
}
