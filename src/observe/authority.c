#include "quad/authority.h"
#include "observe/finite.h"
#include "batch.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    QWorld *w;
    QwPhen subject;
    QaRecord *log;
    uint32_t length;
    uint64_t highest;
} Branch;

struct QaSession {
    const QIr *ir;
    uint64_t seed;
    QiOptions opt;
    Branch current;
    QaFrame frame;
    QaChange *delta;
};

static void discard(Branch *b)
{
    qw_free(b->w);
    free(b->log);
    *b=(Branch){0};
}

static QwStatus build(const QaSession *s, Branch *b)
{
    const QiRelation *r=s->ir->relation;
    b->log=calloc(r->history,sizeof *b->log);
    if (!b->log) return QW_ENOMEM;
    QwStatus st=qi_instantiate(s->ir,s->seed,&s->opt,&b->w,NULL);
    if (!st && !qw_isolated(b->w)) st=QW_EKERNEL;
    if (!st) st=qw_instance(b->w,r->authority->name,&b->subject);
    if (st) discard(b);
    return st;
}

QwStatus qa_open(const QIr *ir, uint64_t seed, const QiOptions *opt, QaSession **out)
{
    if (!out) return QW_ENAME;
    *out=NULL;
    const QiRelation *r=ir ? ir->relation : NULL;
    if (!r || !r->authority) return QW_EOWNER;
    if (!(r->prior & r->authority->winning)) return QW_EINAPPLICABLE;
    if (opt) for (size_t i=0; i<opt->nkernels; i++) {
        const QkKernel *k=opt->kernels[i];
        if (!k || !(k->flags&QK_ISOLATED)) return QW_EKERNEL;
    }
    QaSession *s=calloc(1,sizeof *s);
    if (!s) return QW_ENOMEM;
    s->ir=ir;
    s->seed=seed;
    if (opt) s->opt=*opt;
    QwStatus st=build(s,&s->current);
    if (!st) st=qw_run(s->current.w,0);
    if (st) { qa_close(s); return st; }
    *out=s;
    return QW_OK;
}

void qa_close(QaSession *s)
{
    if (!s) return;
    discard(&s->current);
    free(s->delta);
    free(s);
}

const QWorld *qa_world(const QaSession *s) { return s ? s->current.w : NULL; }
uint64_t qa_revision(const QaSession *s) { return s ? s->frame.revision : 0; }

const QaRecord *qa_history(const QaSession *s, uint32_t *size)
{
    if (!s || !size) return NULL;
    *size=s->current.length;
    return s->current.log;
}

static QaRecord live(const Branch *b)
{
    return b->length && b->log[b->length-1].command.action!=QA_END ?
        b->log[b->length-1] : (QaRecord){0};
}

enum { AXES=2*QP_REGISTERS+QP_COMMANDS+QP_FIELDS };
typedef struct { size_t n; QnCell cell[AXES]; uint64_t value[AXES]; } Assignment;

/* Combine aliases and keep the writes in cell order for the public log. */
static void pin(const QIr *ir, Assignment *a, uint32_t cell, int bit)
{
    size_t i=0;
    while (i<a->n && a->cell[i]<cell) i++;
    if (i==a->n || a->cell[i]!=cell) {
        memmove(a->cell+i+1,a->cell+i,(a->n-i)*sizeof *a->cell);
        memmove(a->value+i+1,a->value+i,(a->n-i)*sizeof *a->value);
        a->cell[i]=cell;
        a->value[i]=ir->cells[cell].mask;
        a->n++;
    }
    if (bit>=0) a->value[i]&=1u<<bit;
}

static QwStatus assign(const QIr *ir, QWorld *w, bool active, unsigned x, int u, int y)
{
    const QiRelation *r=ir->relation;
    Assignment a={0};
    for (unsigned j=0; j<r->registers; j++) {
        pin(ir,&a,r->reg[j].before.cell,active ? (int)((x>>j)&1) : -1);
        pin(ir,&a,r->reg[j].after,y<0 ? -1 : ((y>>j)&1));
    }
    for (unsigned j=0; j<r->commands; j++) pin(ir,&a,r->command[j].cell,u<0 ? -1 : ((u>>j)&1));
    for (unsigned j=0; j<r->outputs; j++)
        pin(ir,&a,ir->observations[r->field[j]].cell,active ? ((r->value[x]>>j)&1) : -1);
    return qw_stage_sets(w,a.cell,a.value,a.n);
}

static QwStatus perform(const QaSession *s, Branch *b, QaCommand cmd, uint64_t identity)
{
    const QiRelation *r=s->ir->relation;
    if (b->length>=r->history) return QW_EINAPPLICABLE;
    if ((unsigned)cmd.action>QA_END || (cmd.action!=QA_STEP && (cmd.check || cmd.input))) return QW_ETYPE;
    QaRecord prior=live(b), result={.command=cmd};
    QwStatus st;
    if (cmd.action==QA_START) {
        if (prior.lifetime || (!identity && b->highest==UINT64_MAX)) return QW_ELIFE;
        result.lifetime=identity ? identity : ++b->highest;
        if (result.lifetime>b->highest) b->highest=result.lifetime;
        result.state=__builtin_ctzll(r->prior);
        st=qw_start(b->w,b->subject);
        if (!st) st=assign(s->ir,b->w,true,result.state,-1,-1);
    } else {
        if (!prior.lifetime || !qw_alive(b->w,b->subject)) return QW_ELIFE;
        result.lifetime=prior.lifetime;
        if (cmd.action==QA_END) {
            result.state=prior.state;
            st=qw_end(b->w,b->subject);
            if (!st) st=assign(s->ir,b->w,false,0,-1,-1);
        } else {
            st=qa_choose(r,prior.state,cmd.input,NULL,&result.state);
            if (!st) st=assign(s->ir,b->w,true,prior.state,cmd.input,result.state);
            if (!st) st=qw_run(b->w,qw_now(b->w)+1);
            if (!st) st=assign(s->ir,b->w,true,result.state,-1,-1);
            if (!st && cmd.check && result.state!=cmd.expected) st=QW_ECONTRADICTION;
        }
    }
    if (st) return st;
    result.tick=qw_now(b->w);
    result.answer=r->value[result.state];
    b->log[b->length++]=result;
    return QW_OK;
}

static bool equal(QaRecord a, QaRecord b)
{
    return a.lifetime==b.lifetime && a.command.action==b.command.action && a.command.input==b.command.input &&
        a.command.check==b.command.check && (!a.command.check || a.command.expected==b.command.expected) &&
        a.tick==b.tick && a.state==b.state && a.answer==b.answer;
}

static QwStatus publish(QaSession *s, Branch *b, const QaFrame **out)
{
    Branch *a=&s->current;
    unsigned n=a->length>b->length ? a->length : b->length;
    QaChange *rows=n ? malloc(n*sizeof *rows) : NULL;
    if (n && !rows) return QW_ENOMEM;
    QaFrame f={.previous=s->frame.revision,.revision=s->frame.revision+1,.time=qw_now(b->w),
               .prior=live(a),.live=live(b),.length=b->length,.changes=rows};
    for (unsigned i=0; i<n; i++) {
        QaRecord x=i<a->length ? a->log[i] : (QaRecord){0};
        QaRecord y=i<b->length ? b->log[i] : (QaRecord){0};
        if (!equal(x,y)) rows[f.count++]=(QaChange){i+1,x,y};
    }
    discard(a);
    *a=*b;
    *b=(Branch){0};
    free(s->delta);
    s->delta=rows;
    s->frame=f;
    *out=&s->frame;
    return QW_OK;
}

QwStatus qa_commit(QaSession *s, uint64_t parent, const QaCommand *cmd, size_t n, const QaFrame **out)
{
    if (!s || !out || !cmd || !n) return QW_ENAME;
    if (parent!=s->frame.revision || parent==UINT64_MAX) return QW_ETIME;
    if (n>s->ir->relation->history-s->current.length) return QW_EINAPPLICABLE;
    Branch b={0};
    QwStatus st=build(s,&b);
    if (st) return st;
    st=qw_stage_world(s->current.w,b.w);
    b.highest=s->current.highest;
    b.length=s->current.length;
    memcpy(b.log,s->current.log,b.length*sizeof *b.log);
    for (size_t i=0; !st && i<n; i++) st=perform(s,&b,cmd[i],0);
    if (!st) st=publish(s,&b,out);
    discard(&b);
    return st;
}

bool qa_verify(const QaSession *s)
{
    Branch b={0};
    if (!s || build(s,&b)!=QW_OK) return false;
    bool ok=qw_run(b.w,0)==QW_OK;
    for (unsigned i=0; ok && i<s->current.length; i++) {
        const QaRecord *v=s->current.log+i;
        ok=!perform(s,&b,v->command,v->lifetime) && equal(b.log[i],*v);
    }
    ok=ok && qw_hash(b.w)==qw_hash(s->current.w) && qw_now(b.w)==qw_now(s->current.w) &&
        qw_alive(b.w,b.subject)==qw_alive(s->current.w,s->current.subject);
    discard(&b);
    return ok;
}
