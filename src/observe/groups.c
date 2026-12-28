#include "observe/monitor.h"
#include <stdlib.h>
#include <string.h>

struct QpGroups {
    const QiRelation *law;
    uint8_t *values[QP_REGISTERS];
    uint16_t *signature[QP_REGISTERS];
};

static QpGroups *create(const QiRelation *r)
{
    QpGroups *g=calloc(1,sizeof *g);
    if (g) g->law=r;
    return g;
}

QpGroups *qp_groups_new(const QiRelation *r)
{
    QpGroups *g=create(r);
    if (!g) return NULL;
    unsigned seed=__builtin_ctzll(r->prior);
    for (unsigned j=0; j<r->composition->count; j++) {
        if (r->composition->parts[j].depth<=r->history) continue;
        g->values[j]=malloc(r->lanes);
        if (!g->values[j]) { qp_groups_free(g); return NULL; }
        memset(g->values[j],seed & r->composition->parts[j].registers,r->lanes);
    }
    return g;
}

void qp_groups_free(QpGroups *g)
{
    if (!g) return;
    for (unsigned i=0; i<QP_REGISTERS; i++) { free(g->values[i]); free(g->signature[i]); }
    free(g);
}

QpGroups *qp_groups_copy(const QpGroups *g)
{
    QpGroups *next=create(g->law);
    if (!next) return NULL;
    for (unsigned j=0; j<QP_REGISTERS; j++) if (g->values[j]) {
        next->values[j]=malloc(g->law->lanes);
        if (!next->values[j]) { qp_groups_free(next); return NULL; }
        memcpy(next->values[j],g->values[j],g->law->lanes);
        if (g->signature[j]) {
            size_t size=g->law->lanes * sizeof(uint16_t);
            next->signature[j]=malloc(size);
            if (!next->signature[j]) { qp_groups_free(next); return NULL; }
            memcpy(next->signature[j],g->signature[j],size);
        }
    }
    return next;
}

size_t qp_groups_bytes(const QpGroups *g)
{
    if (!g) return 0;
    size_t bytes=sizeof *g;
    for (unsigned j=0; j<QP_REGISTERS; j++) if (g->values[j]) bytes+=g->law->lanes;
    for (unsigned j=0; j<QP_REGISTERS; j++) if (g->signature[j]) bytes+=g->law->lanes*sizeof(uint16_t);
    return bytes;
}

/* Replay just the longest required suffix. All cold groups see the
 * same raw commands, even if their consumers project different bits. */
static unsigned replay(const QpMonitor *m, unsigned lane, unsigned depth,
                       const QpRecord *pending, QpFrame *f)
{
    const QiRelation *r=m->law;
    unsigned x=__builtin_ctzll(r->prior);
    uint64_t end=m->history->steps + !!pending;
    uint64_t start=depth<end ? end-depth : 0;
    for (uint64_t i=start+1; i<=end; i++) {
        const QpRecord *row=pending && i==end ? pending : qp_row(m->history,i);
        unsigned command=qp_decode(r,row,lane).command.value;
        x=__builtin_ctzll(r->next[x][command]);
        if (f) f->work++;
    }
    if (f) f->restored++;
    return x;
}

static unsigned combine(const QpMonitor *m, const QpGroups *g, unsigned lane, unsigned fields,
                        const QpRecord *pending, QpFrame *f)
{
    const QiComposition *c=g->law->composition;
    unsigned needed=qp_required(g->law,fields), value=0, cold=0, depth=0;
    for (unsigned j=0; j<c->count; j++) {
        const QiPart *p=&c->parts[j];
        if (!(needed & p->registers)) continue;
        if (g->values[j]) value|=g->values[j][lane];
        else {
            cold|=p->registers;
            if (depth<p->depth) depth=p->depth;
        }
    }
    if (cold) value|=replay(m,lane,depth,pending,f)&cold;
    return value;
}

unsigned qp_group_value(const QpMonitor *m, unsigned lane, unsigned fields, QpFrame *f)
{
    return combine(m,m->groups,lane,fields,NULL,f);
}

static unsigned live_groups(const QpMonitor *m)
{
    const QiRelation *r=m->law;
    const QiComposition *c=r->composition;
    unsigned required=qp_required(r,m->frame.fields), active=0;
    for (unsigned i=c->count; i--;) {
        const QiPart *part=&c->parts[i];
        if (part->depth>r->history || (active&(1u<<i)) ||
            ((required&part->registers) && (uint64_t)m->count*(part->depth+1)>=r->lanes) ||
            (m->opt.promotion_limit && (uint64_t)part->depth*r->lanes>m->opt.promotion_limit))
            active|=part->parents|(1u<<i);
    }
    return active;
}

typedef struct {
    const QpMonitor *m;
    QpGroups *next;
    const QpRecord *row;
    const uint8_t *before[QP_REGISTERS];
    unsigned active, missing, depth, skipped[QP_WORKERS];
} GroupTask;

static QwStatus group_range(void *arg, unsigned rank, unsigned begin, unsigned end, QpFrame *f)
{
    GroupTask *task=arg;
    const QpMonitor *m=task->m;
    const QiRelation *r=m->law;
    const QiComposition *c=r->composition;
    const QpGroups *old=m->groups;
    QpGroups *next=task->next;
    const QpRecord *row=task->row;
    const uint8_t *const *before=task->before;
    unsigned active=task->active, missing=task->missing, depth=task->depth;
    if (missing) for (uint32_t lane=begin; lane<end; lane++) {
        unsigned x=replay(m,lane,depth,NULL,f);
        for (unsigned j=0; j<c->count; j++) if (missing&(1u<<j))
            next->values[j][lane]=x&c->parts[j].registers;
    }
    /* Reverse order keeps freshly promoted parent values intact until
     * the last consumer reads them. A group reads its own old bit first. */
    for (unsigned j=c->count; j--;) {
        if (!(active&(1u<<j))) continue;
        const QiPart *part=&c->parts[j];
        unsigned skipped=0;
        for (unsigned lane=begin; lane<end; lane++) {
            unsigned x=0;
            for (unsigned i=0; i<=j; i++) if (part->parents&(1u<<i))
                x|=c->parts[i].representative[j][before[i][lane]];
            unsigned u=part->commands ? (qp_decode(r,row,lane).command.value&part->commands) : 0;
            unsigned key=(u<<QP_REGISTERS)|x;
            next->signature[j][lane]=(uint16_t)key;
            if (old->signature[j] && old->signature[j][lane]==key) {
                next->values[j][lane]=before[j][lane];
                skipped++;
            } else {
                next->values[j][lane]=__builtin_ctzll(r->next[x][u]) & part->registers;
                f->work++;
            }
        }
        if (skipped) task->skipped[rank]|=1u<<j;
    }
    return QW_OK;
}

static QwStatus evolve(const QpMonitor *m, QpGroups *next, unsigned active,
                       const QpRecord *row, QpFrame *f)
{
    const QiRelation *r=m->law;
    const QiComposition *c=r->composition;
    const QpGroups *old=m->groups;
    GroupTask task={.m=m,.next=next,.row=row,.active=active};
    unsigned missing=0, depth=0;
    for (unsigned j=0; j<c->count; j++) {
        const QiPart *part=&c->parts[j];
        if (!(active&(1u<<j))) { f->groups[QP_DEFERRED]++; continue; }
        next->values[j]=malloc(r->lanes);
        next->signature[j]=malloc(r->lanes*sizeof(uint16_t));
        if (!next->values[j] || !next->signature[j]) return QW_ENOMEM;
        task.before[j]=old->values[j];
        if (!task.before[j]) {
            task.before[j]=next->values[j];
            missing|=1u<<j;
            if (part->depth>depth) depth=part->depth;
            f->promoted+=r->lanes;
        }
    }
    task.missing=missing;
    task.depth=depth;
    if (!active) return QW_OK;
    QwStatus st=qp_parallel(m,r->lanes,1,group_range,&task,f);
    if (st) return st;
    unsigned reused=0;
    for (unsigned i=0; i<qp_workers(m); i++) reused|=task.skipped[i];
    f->groups[QP_INCREMENTAL]=__builtin_popcount(reused);
    f->groups[QP_CONTINUOUS]=__builtin_popcount(active&~reused);
    return QW_OK;
}

typedef struct {
    const QpMonitor *m;
    const QpGroups *groups;
    const QpRecord *row;
    QpRow *fresh;
    unsigned fields;
} GroupView;

static QwStatus group_rows(void *arg, unsigned rank, unsigned begin, unsigned end, QpFrame *f)
{
    (void)rank;
    const GroupView *v=arg;
    for (unsigned i=begin; i<end; i++) {
        unsigned lane=v->m->view[i].lane;
        unsigned x=combine(v->m,v->groups,lane,v->fields,v->row,f);
        v->fresh[i]=(QpRow){lane,qp_bit(v->m->law->value[x]&v->fields)};
    }
    return QW_OK;
}

QwStatus qp_group_step(QpMonitor *m, const QpRecord *row, QpFrame f, const QpFrame **out)
{
    const QiRelation *r=m->law;
    QpGroups *next=create(r);
    if (!next) return QW_ENOMEM;
    f.policy=QP_COMPOSED;
    f.reason="port classes";
    QwStatus st=evolve(m,next,live_groups(m),row,&f);
    if (st) { qp_groups_free(next); return st; }
    QpRow *fresh=m->count ? malloc(m->count*sizeof *fresh) : NULL;
    if (m->count && !fresh) { qp_groups_free(next); return QW_ENOMEM; }
    GroupView v={m,next,row,fresh,f.fields};
    st=qp_parallel(m,m->count,1,group_rows,&v,&f);
    if (!st) st=qp_publish(m,f,fresh,m->count,out);
    if (st) { free(fresh); qp_groups_free(next); return st; }
    qp_groups_free(m->groups);
    m->groups=next;
    return QW_OK;
}
