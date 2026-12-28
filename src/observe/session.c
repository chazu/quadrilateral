#include "observe/word.h"
#include "observe/symbolic.h"
#include "observe/finite.h"
#include "observe/facts.h"
#include "batch.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    QoFrame frame;
    QoValue *values;
    QoChange *changes;
    QxBelief belief;
    QxDual *dual;
} Revision;

typedef struct {
    Revision published;
    QrelStore *relations;
    QxSample *history;
    unsigned capacity;
    bool verify;
} Mixed;

struct QxSession {
    const QIr *ir;
    QWorld *world;
    QxRing *ring;
    Mixed *mixed;
    QxFrame frame;
    QpOptions options;
};

static void discard(Revision *r)
{
    qrel_dispose(&r->frame.relations);
    free(r->values);
    free(r->changes);
    free(r->dual);
}

void qx_close(QxSession *s)
{
    if (!s) return;
    qw_free(s->world);
    qx_ring_close(s->ring);
    if (s->mixed) {
        discard(&s->mixed->published);
        qrel_free(s->mixed->relations);
        free(s->mixed->history);
        free(s->mixed);
    }
    free(s);
}

const QWorld *qx_world(const QxSession *s) { return s ? s->world : NULL; }

static QwStatus mixed_start(QxSession *s, bool verify)
{
    const QIr *ir=s->ir;
    if (!qw_isolated(s->world)) return QW_EKERNEL;
    Mixed *m=s->mixed=calloc(1,sizeof *m);
    if (!m) return QW_ENOMEM;
    m->verify=verify;
    if (ir->affine) {
        QwStatus st=qx_begin(ir->affine,&m->published.belief);
        if (st) return st;
        if (verify && !(m->published.dual=calloc(1,sizeof(QxDual)))) return QW_ENOMEM;
    }
    if (ir->relation) {
        s->frame.states=ir->relation->prior&ir->relation->legal;
        if (!s->frame.states) return QW_ECONTRADICTION;
        m->capacity=ir->relation->history;
        if (m->capacity && !(m->history=calloc(m->capacity,sizeof *m->history))) return QW_ENOMEM;
    }
    if (ir->relations && !(m->relations=qrel_new(ir->relations))) return QW_ENOMEM;
    return QW_OK;
}

QwStatus qx_open(const QIr *ir, const QpOptions *options, bool verify, QxSession **out)
{
    if (!out) return QW_ENAME;
    *out=NULL;
    if (!ir || (!ir->word && !ir->bridge)) return QW_ETYPE;
    QxSession *s=calloc(1,sizeof *s);
    if (!s) return QW_ENOMEM;
    s->ir=ir;
    s->frame.watch=QX_NONE;
    if (options) s->options=*options;
    QwStatus st=qi_instantiate(ir,s->options.seed,s->options.world_options,&s->world,NULL);
    if (!st && !qw_isolated(s->world)) st=QW_EKERNEL;
    if (!st) st=qw_run(s->world,0);
    if (!st && ir->word) st=qx_ring_open(ir->word,&s->options,verify,&s->ring);
    if (!st && ir->bridge) st=mixed_start(s,verify);
    if (st) { qx_close(s); return st; }
    *out=s;
    return QW_OK;
}

QwStatus qx_sample(const QxSession *s, uint64_t step, QxSample *out)
{
    if (!s || !s->mixed || !out) return QW_ENAME;
    const Mixed *m=s->mixed;
    if (!step || step>s->frame.step || s->frame.step-step>=m->capacity) return QW_ETIME;
    *out=m->history[(step-1)%m->capacity];
    return QW_OK;
}

static QwStatus stage(const QIr *ir, QWorld *w, const QxRequest *q)
{
    if (!!q->owner!=!!q->model || q->count>ir->ncells || (q->count && !q->inputs)) return QW_ETYPE;
    if (q->owner) {
        QwStatus st=qi_switch(ir,w,q->owner,q->model);
        if (st) return st;
    }
    if (!q->count) return QW_OK;
    QnCell *cells=malloc(q->count*sizeof *cells);
    QInterval *values=malloc(q->count*sizeof *values);
    QwStatus st=!cells || !values ? QW_ENOMEM : QW_OK;
    for (unsigned i=0; !st && i<q->count; i++) {
        const QxInput *v=q->inputs+i;
        if (!v->path || !v->kind || qw_find(w,v->path,cells+i) || cells[i]>=ir->ncells) { st=QW_ENAME; break; }
        const QiCell *c=ir->cells+cells[i];
        if (c->domain!=QI_INTERVAL || strcmp(ir->kinds[c->kind].name,v->kind)) st=QW_ETYPE;
        if (c->model!=QI_NONE) {
            const char *active=qw_active_model(w,c->phen);
            if (!active || strcmp(active,ir->phens[c->phen].models[c->model])) st=QW_EOWNER;
        }
        for (unsigned j=0; j<i; j++) if (cells[i]==cells[j]) st=QW_EDUP;
        values[i]=v->value;
    }
    if (!st) st=qw_stage_intervals(w,cells,values,q->count);
    free(cells);
    free(values);
    return st;
}

/* A whole command is possible only if every pair of thresholds on the
 * same interval respects their order. This also handles equal levels.
 * Intersecting these half-lines with a closed interval is then exact. */
static bool ordered(const QIr *ir, unsigned u)
{
    const QiBridge *b=ir->bridge;
    for (unsigned i=0; i<b->count; i++) if (u&(1u<<b->port[i].command)) {
        const QiObservation *a=ir->observations+b->port[i].observation;
        for (unsigned j=0; j<b->count; j++) if (!(u&(1u<<b->port[j].command))) {
            const QiObservation *z=ir->observations+b->port[j].observation;
            if (a->cell==z->cell && a->threshold>=z->threshold) return false;
        }
    }
    return true;
}

static QwStatus finite_step(const QxSession *s, const QWorld *w, const QxRequest *q, QxFrame *f)
{
    const QIr *ir=s->ir;
    const QiRelation *r=ir->relation;
    const QiBridge *b=ir->bridge;
    if (!qp_valid(r,q->finite)) return QW_ETYPE;
    if (q->finite.command.known&b->owned) return QW_EOWNER;
    f->states=s->frame.states;
    if (q->advance) {
        QpEvidence e=q->finite;
        for (unsigned i=0; i<b->count; i++) {
            const QiEvidencePort *p=b->port+i;
            QoValue v;
            QwStatus st=qo_read(ir,w,p->observation,&v);
            if (st || v.kind!=QO_TRUTH) return st ? st : QW_ETYPE;
            if (v.truth==QO_UNKNOWN) continue;
            e.command.known|=1u<<p->command;
            if (v.truth==QO_TRUE) e.command.value|=1u<<p->command;
        }
        f->sample.finite=e;
        uint64_t next=0, check=0;
        for (unsigned u=0; u<(1u<<r->commands); u++) {
            if (!qp_match(u,e.command) || !ordered(ir,u)) continue;
            f->sample.commands|=1u<<u;
            QpEvidence fixed={{u,(1u<<r->commands)-1},e.reading};
            next|=qp_image(r,f->states,fixed,NULL);
            if (s->mixed->verify) {
                QpProjection ref;
                QwStatus st=qp_project(r,f->states,fixed,qp_universe(r),qp_fields(r),&ref);
                if (st) return st;
                check|=ref.after;
            }
        }
        if (!next || (s->mixed->verify && next!=check)) return QW_ECONTRADICTION;
        f->states=next;
    }
    f->tuples=qp_answers(r,f->states,qp_fields(r));
    f->added=f->tuples&~s->frame.tuples;
    f->removed=s->frame.tuples&~f->tuples;
    return QW_OK;
}

static QwStatus observations(const QxSession *s, const QWorld *w, Revision *p, QxFrame *f, bool advance)
{
    const QIr *ir=s->ir;
    const QiRelation *r=ir->relation;
    const Revision *old=&s->mixed->published;
    p->values=calloc(ir->nobservations+1,sizeof *p->values);
    p->changes=calloc(ir->nobservations+1,sizeof *p->changes);
    if (!p->values || !p->changes) return QW_ENOMEM;
    p->frame=(QoFrame){.ir=ir,.subscription=1,.revision=f->revision,.previous=f->revision-1,
        .snapshot=f->revision==1,.lineage=1,.time=qw_now(w),.changes=p->changes,.reads=ir->nobservations};
    for (unsigned i=0; i<ir->nobservations; i++) {
        unsigned j=0;
        if (r) while (j<r->outputs && r->field[j]!=i) j++;
        if (r && j<r->outputs) {
            uint64_t tuples=f->tuples;
            unsigned truth=0;
            while (tuples) truth|=1u<<((qp_first_bit(&tuples)>>j)&1);
            p->values[i]=(QoValue){.kind=QO_TRUTH,.truth=truth};
        } else {
            QwStatus st=qo_read(ir,w,i,p->values+i);
            if (st) return st;
        }
        QoValue before=old->values ? old->values[i] : (QoValue){0};
        if (!qo_equal(before,p->values[i]))
            p->changes[p->frame.count++]=(QoChange){i,before,p->values[i]};
    }
    return qrel_sample(s->mixed->relations,old->values,&p->frame,advance,&p->frame.relations);
}

static QwStatus affine(const QxSession *s, const QxRequest *q, Revision *p, QxFrame *f)
{
    const Revision *old=&s->mixed->published;
    const QiAffine *a=s->ir->affine;
    p->belief=old->belief;
    QxPacket e=f->sample.affine;
    QwStatus st=qx_update(a,&p->belief,q->advance,e.command,e.reading);
    if (old->dual && (st==QW_OK || st==QW_ECONTRADICTION)) {
        p->dual=malloc(sizeof *p->dual);
        if (!p->dual) return QW_ENOMEM;
        *p->dual=*old->dual;
        if (!qx_verify(p->dual,a,q->advance,e.command,e.reading,&p->belief,st)) return QW_ESNAPSHOT;
    }
    if (!st) f->target=qx_target(a,&p->belief);
    return st;
}

static QwStatus mixed_request(QxSession *s, const QxRequest *q, QxFrame *f)
{
    const QIr *ir=s->ir;
    Mixed *m=s->mixed;
    Revision p={0};
    QWorld *w=NULL;
    QwStatus st=qi_instantiate(ir,s->options.seed,s->options.world_options,&w,NULL);
    if (!st) st=qw_stage_world(s->world,w);
    if (!st) st=stage(ir,w,q);
    if (!st) st=qw_run(w,qw_now(w));
    f->sample=(QxSample){.step=f->step,.drive=q->drive,
        .affine=q->affine ? *q->affine : (QxPacket){QX_UNKNOWN,QX_UNKNOWN}};
    if (!st && ir->relation) st=finite_step(s,w,q,f);
    if (!st && ir->affine) st=affine(s,q,&p,f);
    if (!st && q->advance) st=qw_run(w,(int64_t)f->step);
    if (!st) st=observations(s,w,&p,f,q->advance);
    /* Stage the ring last. It writes only private buffers until every
     * requested value has passed the optional source comparison. */
    if (!st && s->ring) st=qx_ring_apply(s->ring,q,f);
    if (st) { qw_free(w); discard(&p); return st; }
    qw_free(s->world);
    s->world=w;
    qrel_accept(m->relations,&p.frame.relations,p.frame.snapshot);
    discard(&m->published);
    m->published=p;
    f->observations=&m->published.frame;
    f->values=p.values;
    if (ir->affine) f->belief=&m->published.belief;
    if (m->capacity && q->advance) m->history[(f->step-1)%m->capacity]=f->sample;
    f->retained+=sizeof *m+(ir->nobservations+1)*(sizeof(QoValue)+sizeof(QoChange))+
                 m->capacity*sizeof(QxSample)+qrel_bytes(m->relations)+p.frame.relations.count*sizeof(QrelChange);
    return QW_OK;
}

QwStatus qx_request(QxSession *s, const QxRequest *q, const QxFrame **out)
{
    if (!s || !q || !out) return QW_ENAME;
    if (s->frame.revision==UINT64_MAX || (q->advance && s->frame.step>=INT64_MAX-1)) return QW_ETIME;
    bool finite=q->finite.command.known || q->finite.command.value || q->finite.reading.known || q->finite.reading.value;
    if ((!s->ir->affine && q->affine) || (finite && (!s->ir->relation || !q->advance)) ||
        (!s->mixed && (q->count || q->owner || q->model)) ||
        (!s->ring && (q->drive.a || q->drive.b || q->watch!=QX_KEEP))) return QW_ETYPE;
    QxFrame f={.revision=s->frame.revision+1,.step=s->frame.step+q->advance,
               .watch=s->frame.watch,.site=s->frame.site,.target=QX_UNKNOWN};
    QwStatus st;
    if (s->mixed) st=mixed_request(s,q,&f);
    else {
        st=qx_ring_apply(s->ring,q,&f);
        /* The standalone ring has a clock without kernels, physical
         * state or callbacks. Its only time check preceded the update. */
        if (!st && q->advance) st=qw_run(s->world,(int64_t)f.step);
    }
    if (st) return st;
    f.retained+=sizeof *s;
    s->frame=f;
    *out=&s->frame;
    return QW_OK;
}
