#include "observe/word.h"
#include "batch.h"
#include <stdlib.h>

struct QxSession {
    const QIr *ir;
    QWorld *world;
    QxRing *ring;
    QxFrame frame;
    QpOptions options;
};

void qx_close(QxSession *s)
{
    if (!s) return;
    qw_free(s->world);
    qx_ring_close(s->ring);
    free(s);
}

const QWorld *qx_world(const QxSession *s) { return s ? s->world : NULL; }

QwStatus qx_open(const QIr *ir, const QpOptions *options, bool verify, QxSession **out)
{
    if (!out) return QW_ENAME;
    *out=NULL;
    if (!ir || !ir->word || ir->relation || ir->affine || ir->ntimelines || ir->nphens) return QW_ETYPE;
    QxSession *s=calloc(1,sizeof *s);
    if (!s) return QW_ENOMEM;
    s->ir=ir;
    s->frame.watch=QX_NONE;
    if (options) s->options=*options;
    QwStatus st=qi_instantiate(ir,s->options.seed,s->options.world_options,&s->world,NULL);
    if (!st) st=qw_run(s->world,0);
    if (!st) st=qx_ring_open(ir->word,&s->options,verify,&s->ring);
    if (st) { qx_close(s); return st; }
    *out=s;
    return QW_OK;
}

QwStatus qx_request(QxSession *s, const QxRequest *q, const QxFrame **out)
{
    if (!s || !q || !out) return QW_ENAME;
    if (s->frame.revision==UINT64_MAX || (q->advance && s->frame.step>=INT64_MAX-1)) return QW_ETIME;
    QxFrame f={.revision=s->frame.revision+1,.step=s->frame.step+q->advance,
               .watch=s->frame.watch,.site=s->frame.site};
    QwStatus st=qx_ring_apply(s->ring,q,&f);
    if (st) return st;
    /* A clock with no kernels, physical state or callbacks has no
     * failure after the time check above. */
    if (q->advance && (st=qw_run(s->world,(int64_t)f.step))) return st;
    f.retained+=sizeof *s;
    s->frame=f;
    *out=&s->frame;
    return QW_OK;
}
