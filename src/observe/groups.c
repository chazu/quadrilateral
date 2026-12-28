#include "observe/monitor.h"
#include <stdlib.h>
#include <string.h>

struct QpGroups {
    const QiRelation *law;
    uint8_t *values[QP_REGISTERS];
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
        g->values[j]=malloc(r->lanes);
        if (!g->values[j]) { qp_groups_free(g); return NULL; }
        memset(g->values[j],seed & r->composition->parts[j].registers,r->lanes);
    }
    return g;
}

void qp_groups_free(QpGroups *g)
{
    if (!g) return;
    for (unsigned i=0; i<QP_REGISTERS; i++) free(g->values[i]);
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
    }
    return next;
}

size_t qp_groups_bytes(const QpGroups *g)
{
    if (!g) return 0;
    size_t bytes=sizeof *g;
    for (unsigned j=0; j<QP_REGISTERS; j++) if (g->values[j]) bytes+=g->law->lanes;
    return bytes;
}

static unsigned combine(const QpGroups *g, unsigned lane, unsigned fields)
{
    const QiComposition *c=g->law->composition;
    unsigned needed=qp_required(g->law,fields), value=0;
    for (unsigned j=0; j<c->count; j++)
        if (needed & c->parts[j].registers) value|=g->values[j][lane];
    return value;
}

unsigned qp_group_value(const QpMonitor *m, unsigned lane, unsigned fields, QpFrame *f)
{
    (void)f;
    return combine(m->groups,lane,fields);
}

QwStatus qp_group_step(QpMonitor *m, const QpRecord *row, QpFrame f, const QpFrame **out)
{
    const QiRelation *r=m->law;
    const QiComposition *c=r->composition;
    QpGroups *next=create(r);
    if (!next) return QW_ENOMEM;
    f.policy=QP_COMPOSED;
    f.reason="port classes";
    /* Every group reads messages from the same immutable old boundary,
     * including its own feedback. No traversal order can expose a write. */
    for (unsigned j=0; j<c->count; j++) {
        const QiPart *part=&c->parts[j];
        next->values[j]=malloc(r->lanes);
        if (!next->values[j]) { qp_groups_free(next); return QW_ENOMEM; }
        for (unsigned lane=0; lane<r->lanes; lane++) {
            unsigned x=0;
            for (unsigned i=0; i<c->count; i++) if (part->parents & (1u<<i))
                x|=c->parts[i].representative[j][m->groups->values[i][lane]];
            unsigned u=qp_decode(r,row,lane).command.value & part->commands;
            next->values[j][lane]=__builtin_ctzll(r->next[x][u]) & part->registers;
            f.work++;
        }
        f.groups[QP_CONTINUOUS]++;
    }
    QpRow *fresh=m->count ? malloc(m->count*sizeof *fresh) : NULL;
    if (m->count && !fresh) { qp_groups_free(next); return QW_ENOMEM; }
    for (unsigned i=0; i<m->count; i++) {
        uint32_t lane=m->view[i].lane;
        unsigned x=combine(next,lane,f.fields);
        fresh[i]=(QpRow){lane,qp_bit(r->value[x]&f.fields)};
    }
    QwStatus st=qp_publish(m,f,fresh,m->count,out);
    if (st) { free(fresh); qp_groups_free(next); return st; }
    qp_groups_free(m->groups);
    m->groups=next;
    return QW_OK;
}
