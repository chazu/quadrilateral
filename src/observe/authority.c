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
    void *snapshot;
    size_t bytes;
    uint32_t saved_length;
    QaRecord *saved;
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
    free(s->snapshot);
    free(s->saved);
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
        if (!st) qw_set_identity(b->w,b->subject,result.lifetime);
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
        qw_alive(b.w,b.subject)==qw_alive(s->current.w,s->current.subject) &&
        qw_lifetime(b.w,b.subject)==qw_lifetime(s->current.w,s->current.subject);
    discard(&b);
    return ok;
}

QwStatus qa_mark(QaSession *s)
{
    if (!s) return QW_ENAME;
    unsigned n=s->current.length;
    QaRecord *saved=n ? malloc(n*sizeof *saved) : NULL;
    if (n && !saved) return QW_ENOMEM;
    void *data=NULL;
    size_t bytes;
    QwStatus st=qw_snapshot(s->current.w,&data,&bytes);
    if (st) { free(saved); return st; }
    if (n) memcpy(saved,s->current.log,n*sizeof *saved);
    free(s->snapshot);
    free(s->saved);
    s->snapshot=data;
    s->bytes=bytes;
    s->saved_length=n;
    s->saved=saved;
    return QW_OK;
}

QwStatus qa_restore(QaSession *s, uint64_t parent, const QaFrame **out)
{
    if (!s || !out) return QW_ENAME;
    if (!s->snapshot) return QW_ESNAPSHOT;
    if (parent!=s->frame.revision || parent==UINT64_MAX) return QW_ETIME;
    Branch b={0};
    QwStatus st=build(s,&b);
    if (st) return st;
    st=qw_restore(b.w,s->snapshot,s->bytes);
    if (!st) st=qw_rebranch(b.w,s->current.w);
    if (!st) {
        b.highest=s->current.highest;
        b.length=s->saved_length;
        if (b.length) memcpy(b.log,s->saved,b.length*sizeof *b.log);
        st=publish(s,&b,out);
    }
    discard(&b);
    return st;
}

struct QaReader {
    const QiRelation *law;
    uint64_t revision;
    uint32_t n;
    QaRecord *log;
};

QaReader *qa_reader(const QiRelation *law)
{
    if (!law || !law->authority) return NULL;
    QaReader *r=calloc(1,sizeof *r);
    if (!r) return NULL;
    r->log=calloc(law->history,sizeof *r->log);
    if (!r->log) { free(r); return NULL; }
    r->law=law;
    return r;
}

void qa_reader_free(QaReader *r)
{
    if (r) { free(r->log); free(r); }
}

const QaRecord *qa_replica_log(const QaReader *r, uint32_t *length)
{
    if (!r || !length) return NULL;
    *length=r->n;
    return r->log;
}

QwStatus qa_apply(QaReader *r, const QaFrame *f)
{
    if (!r || !f || (f->count && !f->changes)) return QW_ENAME;
    if (f->previous!=r->revision || !f->revision || f->revision!=r->revision+1) return QW_ETIME;
    const QiRelation *law=r->law;
    if (f->length>law->history || f->count>law->history) return QW_ESNAPSHOT;
    uint32_t n=r->n>f->length ? r->n : f->length;
    QaRecord *copy=calloc(law->history,sizeof *copy);
    if (!copy) return QW_ENOMEM;
    memcpy(copy,r->log,r->n*sizeof *copy);
    QaRecord old=live(&(Branch){.log=copy,.length=r->n});
    if (!equal(old,f->prior)) goto invalid;
    for (unsigned i=0; i<f->count; i++) {
        const QaChange *edit=&f->changes[i];
        if (!edit->position || edit->position>n || (i && edit[-1].position>=edit->position) ||
            !equal(copy[edit->position-1],edit->remove) || equal(edit->remove,edit->add)) goto invalid;
        copy[edit->position-1]=edit->add;
    }
    uint64_t last=0;
    int64_t tick=0;
    bool active=false;
    unsigned x=0;
    for (unsigned i=0; i<n; i++) {
        const QaRecord *row=&copy[i];
        if (i>=f->length) { if (row->lifetime) goto invalid; continue; }
        if (row->command.action==QA_START) {
            if (active || row->lifetime<=last) goto invalid;
            active=true;
            last=row->lifetime;
            x=__builtin_ctzll(law->prior);
        } else {
            if (!active || row->lifetime!=last) goto invalid;
            if (row->command.action==QA_END) active=false;
            else if (row->command.action!=QA_STEP || qa_choose(law,x,row->command.input,NULL,&x)) goto invalid;
            else tick++;
        }
        if (row->command.action!=QA_STEP && (row->command.input || row->command.check)) goto invalid;
        if (row->state!=x || row->answer!=law->value[x] || row->tick!=tick ||
            (row->command.check && row->command.expected!=x)) goto invalid;
    }
    if (tick!=f->time || !equal(live(&(Branch){.log=copy,.length=f->length}),f->live)) goto invalid;
    free(r->log);
    r->log=copy;
    r->n=f->length;
    r->revision=f->revision;
    return QW_OK;
invalid:
    free(copy);
    return QW_ESNAPSHOT;
}

QwStatus qa_correct(QaSession *s, uint64_t parent, uint32_t position,
                    QaCommand replacement, const QaFrame **out)
{
    if (!s || !out || replacement.action!=QA_STEP) return QW_ETYPE;
    const Branch *a=&s->current;
    if (parent!=s->frame.revision || parent==UINT64_MAX) return QW_ETIME;
    if (!position || position>a->length || a->log[position-1].command.action!=QA_STEP)
        return QW_ENAME;
    if (a->length-position>=s->ir->relation->authority->corrections) return QW_ETIME;
    Branch b={0};
    QwStatus st=build(s,&b);
    if (st) return st;
    st=qw_run(b.w,0);
    b.highest=a->highest;
    /* Replay only declared inputs and start identities. Stored answers
     * and successor choices are outputs, never inputs to the new branch. */
    for (uint32_t i=0; !st && i<a->length; i++) {
        const QaRecord *row=&a->log[i];
        QaCommand cmd=i+1==position ? replacement : row->command;
        st=perform(s,&b,cmd,row->lifetime);
    }
    if (!st) st=qw_rebranch(b.w,a->w);
    if (!st) st=publish(s,&b,out);
    discard(&b);
    return st;
}
