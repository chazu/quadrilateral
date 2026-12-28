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

struct QxRing {
    const QiWord *law;
    uint32_t *x, *next, *ref, *check;
};

void qx_ring_close(QxRing *r)
{
    if (!r) return;
    free(r->x);
    free(r->next);
    free(r->ref);
    free(r->check);
    free(r);
}

QwStatus qx_ring_open(const QiWord *law, const QpOptions *opt, bool verify, QxRing **out)
{
    if (!law || opt->policy!=QP_CONTINUOUS) return QW_EINAPPLICABLE;
    QxRing *r=calloc(1,sizeof *r);
    if (!r) return QW_ENOMEM;
    r->law=law;
    unsigned n=law->sites;
    r->x=calloc(n,sizeof *r->x);
    r->next=calloc(n,sizeof *r->next);
    if (verify) {
        r->ref=calloc(n,sizeof *r->ref);
        r->check=calloc(n,sizeof *r->check);
    }
    if (!r->x || !r->next || (verify && (!r->ref || !r->check))) {
        qx_ring_close(r);
        return QW_ENOMEM;
    }
    for (unsigned i=0; i<n; i++) r->x[i]=law->seed+i;
    if (verify) memcpy(r->ref,r->x,n*sizeof *r->ref);
    *out=r;
    return QW_OK;
}

static uint32_t evaluate_site(const QiWord *l, const uint32_t *x, unsigned i, QxDrive command)
{
    uint32_t v[NEXT]={0};
    for (unsigned j=0; j<QX_TAPS; j++) if (l->reads&(1u<<j)) v[j]=x[wrap(l->sites,i,j)];
    v[DRIVE]=command.a*(i+1)+command.b;
    return qx_evaluate(&l->step,v,-1);
}

static void swap(uint32_t **a, uint32_t **b)
{
    uint32_t *temp=*a;
    *a=*b;
    *b=temp;
}

QwStatus qx_ring_apply(QxRing *r, const QxRequest *q, QxFrame *f)
{
    const QiWord *l=r->law;
    if ((unsigned)q->watch>QX_ALL || (q->watch==QX_POINT && q->site>=l->sites) ||
        (!q->advance && (q->drive.a || q->drive.b))) return QW_ETYPE;
    if (q->watch!=QX_KEEP) { f->watch=q->watch; f->site=q->site; }
    if (q->advance) {
        for (unsigned i=0; i<l->sites; i++) {
            r->next[i]=evaluate_site(l,r->x,i,q->drive);
            if (r->ref) {
                QwStatus st=qx_reference(l,r->ref,i,q->drive,&r->check[i]);
                if (st || r->check[i]!=r->next[i]) return QW_ECONTRADICTION;
            }
        }
        swap(&r->x,&r->next);
        if (r->ref) swap(&r->ref,&r->check);
        f->work=l->sites;
    }
    f->retained=sizeof *r+2*l->sites*sizeof *r->x;
    if (f->watch==QX_POINT) f->value=r->x[f->site];
    if (f->watch==QX_ALL) f->all=r->x;
    if (f->watch==QX_TOTAL) {
        for (unsigned i=0; i<l->sites; i++) f->value+=r->x[i];
        f->scans=l->sites;
    }
    return QW_OK;
}
