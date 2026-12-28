#include "observe/feedback.h"
#include "observe/facts.h"
#include "front/front.h"

/* Every invocation derives a fresh least solution from the current
 * truth domains. No old circular support is a seed in the next epoch.
 * The network wakes this propagator again after a consequent narrows. */
struct QrelFeedback {
    QWorld *world;
    const QIr *ir;
    QrelStore *empty;
    QoValue *values;
    QwStatus status;
};

static void propagate(QNet *net, void *context, const QnCell *cells, size_t n)
{
    (void)cells; (void)n;
    QrelFeedback *p=context;
    if (p->status) return;
    const QiRelations *s=p->ir->relations;
    for (uint32_t j=0; j<s->nfacts; j++) {
        unsigned v=s->facts[j].observation;
        p->status=qo_read(p->ir,p->world,v,p->values+v);
        if (p->status) return;
    }
    QrelFrame result={0};
    QoFrame inputs={.ir=p->ir};
    p->status=qrel_sample(p->empty,p->values,&inputs,false,&result);
    if (p->status) return;
    for (unsigned i=0; i<s->entails; i++) {
        const QiEntailment *tell=s->tells+i;
        for (unsigned j=0; j<result.count; j++) {
            const QrelChange *v=result.changes+j;
            if (v->table==tell->table && v->key==tell->key && v->delta>0) {
                QnStatus st=qn_tell_set(net,tell->cell,2);
                if (st!=QN_OK && st!=QN_CONTRADICTION) p->status=QW_ETYPE;
                break;
            }
        }
    }
    qrel_dispose(&result);
}

void qrel_feedback_free(QrelFeedback *p)
{
    if (!p) return;
    qrel_free(p->empty);
    free(p->values);
    qf_arena_free(p->ir->mem);
    free(p);
}

QwStatus qrel_feedback_status(const QrelFeedback *p) { return p ? p->status : QW_OK; }

QwStatus qrel_feedback_new(QWorld *w, const QIr *ir, QrelFeedback **out)
{
    const QiRelations *s=ir->relations;
    QrelFeedback *p=calloc(1,sizeof *p);
    if (!p) return QW_ENOMEM;
    p->ir=ir;
    qf_arena_retain(ir->mem);
    p->world=w;
    p->empty=qrel_new(s);
    p->values=calloc(ir->nobservations,sizeof *p->values);
    QnCell *list=malloc(ir->ncells*sizeof *list);
    bool *used=calloc(ir->ncells,1);
    if (!p->empty || !p->values || !list || !used) {
        free(used); free(list); qrel_feedback_free(p);
        return QW_ENOMEM;
    }
    for (unsigned j=0; j<s->nfacts; j++) {
        const QiObservation *v=ir->observations+s->facts[j].observation;
        for (unsigned k=0; k<v->ndependencies; k++) used[v->dependencies[k]]=true;
    }
    for (unsigned j=0; j<s->entails; j++) used[s->tells[j].cell]=true;
    unsigned count=0;
    for (unsigned j=0; j<ir->ncells; j++) if (used[j]) list[count++]=j;
    QnStatus st=qn_custom(qw_net(w),list,count,propagate,p);
    free(list);
    free(used);
    if (st!=QN_OK) { qrel_feedback_free(p); return QW_EKERNEL; }
    *out=p;
    return QW_OK;
}
