#include "observe/word.h"
#include <stdlib.h>
#include <string.h>

uint32_t qx_evaluate(const QiPolynomial *p, const uint32_t *v, int derivative)
{
    uint32_t sum=0;
    for (unsigned i=0; i<p->n; i++) {
        QiTerm m=p->v[i];
        uint32_t value=m.coefficient;
        for (int j=0; j<NEXT; j++) {
            unsigned e=degree(m.powers,j);
            if (j==derivative) {
                value*=e;
                if (e) e--;
            }
            for (unsigned k=0; k<e; k++) value*=v[j];
        }
        sum+=value;
    }
    return sum;
}

/* Evaluate the original two sides with an assigned output. The stack
 * retains source order, including cancelled taps and reversed equations. */
static bool residual(const QiWord *law, const uint32_t *v, uint32_t *out)
{
    uint32_t stack[WORD_DEPTH+3];
    unsigned n=0;
    for (unsigned j=0; j<law->length; j++) {
        QiInstruction op=law->source[j];
        if (op.op=='c' || op.op=='v') {
            if (n>=WORD_DEPTH+3 || (op.op=='v' && op.value>=VARS)) return false;
            stack[n++]=op.op=='c' ? op.value : v[op.value];
        } else {
            if (n<2) return false;
            uint32_t right=stack[--n];
            if (op.op=='+') stack[n-1]+=right;
            else if (op.op=='-') stack[n-1]-=right;
            else if (op.op=='*') stack[n-1]*=right;
            else return false;
        }
    }
    if (n!=1) return false;
    *out=stack[0];
    return true;
}

QwStatus qx_reference(const QiWord *law, const uint32_t *previous, unsigned site,
                      QxDrive command, uint32_t *result)
{
    if (!law || !previous || !result || !law->source || law->length>WORD_OPS ||
        law->sites<3 || law->sites>(1u<<20) || site>=law->sites) return QW_ETYPE;
    uint32_t v[VARS]={0};
    for (unsigned j=0; j<QX_TAPS; j++) v[j]=previous[wrap(law->sites,site,j)];
    v[DRIVE]=command.a*(site+1)+command.b;
    uint32_t a,b;
    if (!residual(law,v,&a)) return QW_ETYPE;
    v[NEXT]=1;
    if (!residual(law,v,&b) || (b-a!=1 && b-a!=UINT32_MAX)) return QW_ETYPE;
    v[NEXT]=b-a==1 ? 0u-a : a;
    if (!residual(law,v,&b) || b) return QW_ECONTRADICTION;
    *result=v[NEXT];
    return QW_OK;
}

typedef struct {
    uint32_t *x, *next;
    uint8_t *dirty, *fresh;
    QxDrive previous;
    bool has_previous;
    unsigned active;
} Vector;

struct QxRing {
    const QiWord *law;
    Vector live;
    uint32_t *ref, *check; /* opt-in independent full evaluation */
    uint32_t sum;
    QpPolicy policy;
    unsigned depth;
    QxDrive *log;
};

static void discard(Vector *v)
{
    free(v->x);
    free(v->next);
    free(v->dirty);
    free(v->fresh);
    *v=(Vector){0};
}

static QwStatus allocate(Vector *v, const QiWord *l, bool dirty, bool seed)
{
    unsigned n=l->sites;
    v->x=calloc(n,sizeof *v->x);
    v->next=calloc(n,sizeof *v->next);
    if (dirty) {
        v->dirty=calloc(n,1);
        v->fresh=calloc(n,1);
    }
    if (!v->x || !v->next || (dirty && (!v->dirty || !v->fresh))) {
        discard(v);
        return QW_ENOMEM;
    }
    if (seed) for (unsigned i=0; i<n; i++) v->x[i]=l->seed+i;
    return QW_OK;
}

void qx_ring_close(QxRing *r)
{
    if (!r) return;
    discard(&r->live);
    free(r->log);
    free(r->ref);
    free(r->check);
    free(r);
}

static uint32_t triangle(unsigned n) { return (uint32_t)((uint64_t)n*(n+1)/2); }

QwStatus qx_ring_open(const QiWord *law, const QpOptions *opt, bool verify, QxRing **out)
{
    if (!law || (unsigned)opt->policy>QP_AUTO) return QW_EINAPPLICABLE;
    unsigned n=law->sites;
    bool replay=law->recovery==QX_SUFFICIENT &&
        (!opt->promotion_limit || (uint64_t)n*law->bound<=opt->promotion_limit);
    if (!replay && opt->policy==QP_DEFERRED) return QW_EINAPPLICABLE;
    QxRing *r=calloc(1,sizeof *r);
    if (!r) return QW_ENOMEM;
    r->law=law;
    r->policy=opt->policy;
    if (replay && (r->policy==QP_AUTO || r->policy==QP_DEFERRED)) r->depth=law->bound;
    r->sum=law->seed*n+triangle(n)-n;
    QwStatus st=QW_OK;
    if (r->depth) {
        r->log=calloc(r->depth,sizeof *r->log);
        if (!r->log) st=QW_ENOMEM;
    } else st=allocate(&r->live,law,r->policy!=QP_CONTINUOUS,true);
    if (!st && verify) {
        r->ref=calloc(n,sizeof *r->ref);
        r->check=calloc(n,sizeof *r->check);
        if (!r->ref || !r->check) st=QW_ENOMEM;
        else for (unsigned i=0; i<n; i++) r->ref[i]=law->seed+i;
    }
    if (st) { qx_ring_close(r); return st; }
    *out=r;
    return QW_OK;
}

static uint32_t evaluate_site(const QiWord *l, const uint32_t *x, unsigned i, QxDrive command)
{
    uint32_t v[NEXT]={0};
    for (unsigned j=0; j<QX_TAPS; j++) if (l->deps&(1u<<j)) v[j]=x[wrap(l->sites,i,j)];
    v[DRIVE]=command.a*(i+1)+command.b;
    return qx_evaluate(&l->step,v,-1);
}

static void swap(uint32_t **a, uint32_t **b)
{
    uint32_t *temp=*a;
    *a=*b;
    *b=temp;
}

static bool same(const Vector *v, QxDrive u)
{
    return v->has_previous && u.a==v->previous.a && u.b==v->previous.b;
}

/* Until commit only the spare arrays of an existing vector change.
 * A changed site schedules all consumers of that site for the next step. */
static void evolve(const QiWord *l, Vector *v, QxDrive u, QxFrame *f)
{
    bool skip=v->dirty && f->policy==QP_INCREMENTAL && same(v,u);
    if (v->fresh) memset(v->fresh,0,l->sites);
    v->active=0;
    for (unsigned i=0; i<l->sites; i++) {
        uint32_t value=v->x[i];
        if (!skip || v->dirty[i]) {
            value=evaluate_site(l,v->x,i,u);
            f->work++;
        }
        v->next[i]=value;
        if (!v->fresh || value==v->x[i]) continue;
        for (unsigned j=0; j<QX_TAPS; j++) if (l->deps&(1u<<j)) {
            unsigned k=wrap(l->sites,i,2*QX_RADIUS-j);
            if (!v->fresh[k]) { v->fresh[k]=1; v->active++; }
        }
    }
    swap(&v->x,&v->next);
    uint8_t *tmp=v->dirty;
    v->dirty=v->fresh;
    v->fresh=tmp;
    v->previous=u;
    v->has_previous=true;
}

static QxDrive command_at(const QxRing *r, const QxFrame *f, const QxRequest *q, uint64_t t)
{
    return q->advance && t==f->step ? q->drive : r->log[(t-1)%r->depth];
}

static QwStatus restore(const QxRing *r, Vector *v, const QxRequest *q, QxFrame *f)
{
    unsigned h=f->step<r->depth ? (unsigned)f->step : r->depth;
    QwStatus st=allocate(v,r->law,r->policy==QP_AUTO,f->step<=h);
    if (st) return st;
    for (uint64_t t=f->step-h+1; t<=f->step; t++)
        evolve(r->law,v,command_at(r,f,q,t),f);
    f->restored=f->work;
    return QW_OK;
}

/* A single tap follows one translated predecessor, regardless of its
 * distance. Multiple taps use a shrinking interval on a periodic cover.
 * Several positions on this cover can denote the same physical site. */
static uint32_t point(const QxRing *r, const QxRequest *q, QxFrame *f)
{
    const QiWord *l=r->law;
    unsigned h=f->step<r->depth ? (unsigned)f->step : r->depth;
    unsigned n=l->sites;
    if (!(l->deps&(l->deps-1))) {
        unsigned k=l->deps ? (unsigned)__builtin_ctz(l->deps) : QX_RADIUS;
        unsigned delta=(n+k-QX_RADIUS)%n;
        unsigned i=(f->site+h*delta)%n;
        uint32_t x=f->step<=h ? l->seed+i : 0;
        for (unsigned j=0; j<h; j++) {
            QxDrive u=command_at(r,f,q,f->step-h+j+1);
            i=(n+i-delta)%n;
            uint32_t v[NEXT]={0};
            v[k]=x;
            v[DRIVE]=u.a*(i+1)+u.b;
            x=qx_evaluate(&l->step,v,-1);
            f->work++;
        }
        return x;
    }
    unsigned reach=h*l->radius, length=2*reach+1;
    uint32_t rows[2][2*QX_RADIUS*QX_HISTORY+1];
    f->transient=sizeof rows;
    for (unsigned j=0; j<length; j++) {
        unsigned i=(f->site+n-reach%n+j)%n;
        rows[0][j]=f->step<=h ? l->seed+i : 0;
    }
    for (unsigned t=0; t<h; t++) {
        QxDrive u=command_at(r,f,q,f->step-h+t+1);
        unsigned edge=(t+1)*l->radius;
        for (unsigned j=edge; j<length-edge; j++) {
            unsigned i=(f->site+n-reach%n+j)%n;
            uint32_t v[NEXT]={0};
            for (unsigned k=0; k<QX_TAPS; k++) if (l->deps&(1u<<k))
                v[k]=rows[t%2][j+k-QX_RADIUS];
            v[DRIVE]=u.a*(i+1)+u.b;
            rows[1-t%2][j]=qx_evaluate(&l->step,v,-1);
            f->work++;
        }
    }
    return rows[h%2][reach];
}

static QpPolicy choose(const QxRing *r, const QxRequest *q, const QxFrame *f)
{
    const QiWord *l=r->law;
    bool wide=f->watch==QX_ALL || (f->watch==QX_TOTAL && !l->closed);
    if (r->policy==QP_DEFERRED) return wide ? QP_CONTINUOUS : QP_DEFERRED;
    if (r->policy!=QP_AUTO) return r->policy;
    bool sparse=q->advance && same(&r->live,q->drive) && 2*r->live.active<l->sites;
    if (!wide && r->depth) {
        unsigned h=r->depth;
        unsigned cone=h;
        if (l->deps&(l->deps-1)) cone+=l->radius*h*(h-1);
        if (f->watch!=QX_POINT || cone<(sparse ? r->live.active : l->sites)) return QP_DEFERRED;
    }
    return sparse ? QP_INCREMENTAL : QP_CONTINUOUS;
}

static uint32_t total(const uint32_t *x, unsigned n)
{
    uint32_t sum=0;
    for (unsigned i=0; i<n; i++) sum+=x[i];
    return sum;
}

static bool matches(const QxRing *r, const QxRequest *q, const Vector *v, uint32_t sum, const QxFrame *f)
{
    const QiWord *l=r->law;
    if (q->advance) for (unsigned i=0; i<l->sites; i++)
        if (qx_reference(l,r->ref,i,q->drive,&r->check[i])) return false;
    const uint32_t *row=q->advance ? r->check : r->ref;
    if (v->x && memcmp(row,v->x,l->sites*sizeof *row)) return false;
    if (l->closed && total(row,l->sites)!=sum) return false;
    if (f->watch==QX_POINT && row[f->site]!=f->value) return false;
    return f->watch!=QX_TOTAL || f->value==total(row,l->sites);
}

QwStatus qx_ring_apply(QxRing *r, const QxRequest *q, QxFrame *f)
{
    const QiWord *l=r->law;
    if ((unsigned)q->watch>QX_ALL || (q->watch==QX_POINT && q->site>=l->sites) ||
        (!q->advance && (q->drive.a || q->drive.b))) return QW_ETYPE;
    if (q->watch!=QX_KEEP) { f->watch=q->watch; f->site=q->site; }
    f->policy=choose(r,q,f);
    bool defer=f->policy==QP_DEFERRED;
    Vector v=defer ? (Vector){0} : r->live;
    if (!defer && !v.x) {
        QwStatus st=restore(r,&v,q,f);
        if (st) return st;
    } else if (v.x && q->advance) evolve(l,&v,q->drive,f);
    uint32_t sum=r->sum;
    if (q->advance && l->closed) {
        uint32_t drive=q->drive.a*triangle(l->sites)+q->drive.b*l->sites;
        sum=l->sum_scale*sum+l->sum_drive*drive+l->sum_bias*l->sites;
    }
    if (f->watch==QX_POINT) f->value=v.x ? v.x[f->site] : point(r,q,f);
    else if (f->watch==QX_ALL) f->all=v.x;
    else if (f->watch==QX_TOTAL) {
        if (l->closed && r->policy!=QP_CONTINUOUS) f->value=sum;
        else { f->value=total(v.x,l->sites); f->scans=l->sites; }
    }
    if (r->ref && !matches(r,q,&v,sum,f)) {
        if (!r->live.x) discard(&v);
        return QW_ECONTRADICTION;
    }
    if (defer) discard(&r->live);
    r->live=v;
    r->sum=sum;
    if (q->advance) {
        if (r->ref) swap(&r->ref,&r->check);
        if (r->depth) r->log[(f->step-1)%r->depth]=q->drive;
    }
    f->retained=sizeof *r+r->depth*sizeof *r->log;
    if (v.x) f->retained+=2*l->sites*(sizeof *v.x+!!v.dirty);
    return QW_OK;
}
