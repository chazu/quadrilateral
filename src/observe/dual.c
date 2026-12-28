#include "observe/symbolic.h"

/* The verifier represents a belief by equations instead of generators.
 * Eliminate the old state, drive and free branch variables together. */
static uint64_t bit(unsigned i) { return UINT64_C(1)<<i; }

static bool test(QxEquation r,unsigned k)
{
    if (k<64) return r.old&bit(k);
    if (k<128) return r.noise&bit(k-64);
    return r.y&bit(k-128);
}

QwStatus qx_eliminate(QxDual *d,const QiAffine *a,bool step,unsigned cmd,unsigned reading)
{
    QxEquation rows[2*QX_WIDTH+2]={0};
    unsigned n=d->n;
    for (unsigned i=0;i<n;i++) {
        rows[i]=d->row[i];
        if (step) { rows[i].old=rows[i].y; rows[i].y=0; }
    }
    if (step) {
        for (unsigned i=0;i<a->width;i++) {
            QxEquation r={.y=bit(i),.rhs=!!(a->column[QX_BIAS]&bit(i))};
            for (unsigned j=0;j<a->width;j++) if (a->column[j]&bit(i)) r.old|=bit(j);
            for (unsigned j=0;j<a->choices.n;j++) if (a->choices.v[j]&bit(i)) r.noise|=bit(j);
            if (a->column[QX_DRIVE]&bit(i)) r.old|=bit(QX_DRIVE);
            rows[n++]=r;
        }
        if (cmd!=QX_UNKNOWN) rows[n++]=(QxEquation){.old=bit(QX_DRIVE),.rhs=cmd};
    }
    if (reading!=QX_UNKNOWN) rows[n++]=(QxEquation){.y=a->reading&(bit(a->width)-1),
                                        .rhs=reading^!!(a->reading&bit(QX_BIAS))};
    unsigned pivots=0;
    for (unsigned k=0;k<128+a->width;k++) {
        unsigned i=pivots;
        while (i<n && !test(rows[i],k)) i++;
        if (i==n) continue;
        QxEquation pivot=rows[i];
        rows[i]=rows[pivots];
        rows[pivots++]=pivot;
        for (i=pivots;i<n;i++) if (test(rows[i],k)) {
            rows[i].old^=pivot.old;
            rows[i].noise^=pivot.noise;
            rows[i].y^=pivot.y;
            rows[i].rhs^=pivot.rhs;
        }
    }
    for (unsigned i=pivots;i<n;i++) if (rows[i].rhs) return QW_ECONTRADICTION;
    QxDual next={0};
    for (unsigned i=0;i<pivots;i++) {
        QxEquation r=rows[i];
        if (r.old || r.noise) continue;
        next.row[next.n++]=r;
    }
    *d=next;
    return QW_OK;
}

bool qx_verify(QxDual *d, const QiAffine *a, bool step, unsigned cmd, unsigned reading,
               const QxBelief *b, QwStatus status)
{
    QxDual next=*d;
    if (qx_eliminate(&next,a,step,cmd,reading)!=status) return false;
    if (status) return status==QW_ECONTRADICTION;
    if (b->diff.n>a->width || next.n+b->diff.n!=a->width) return false;
    for (unsigned i=0; i<next.n; i++) {
        QxEquation r=next.row[i];
        if ((unsigned)__builtin_parityll(r.y&b->point)!=r.rhs) return false;
        for (unsigned j=0; j<b->diff.n; j++) if (__builtin_parityll(r.y&b->diff.v[j])) return false;
    }
    *d=next;
    return true;
}
