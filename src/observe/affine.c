#include "observe/symbolic.h"

static uint64_t bit(unsigned i) { return UINT64_C(1)<<i; }

static uint64_t reduce(const QxSpace *s, uint64_t x)
{
    for (unsigned i=0; i<s->n; i++) {
        uint64_t row=s->v[i];
        if (x&(row&-row)) x^=row;
    }
    return x;
}

static void insert(QxSpace *s, uint64_t x)
{
    x=reduce(s,x);
    if (x && s->n<QX_WIDTH) s->v[s->n++]=x;
}

static bool valid(const QiAffine *law)
{
    return law && law->width && law->width<=QX_WIDTH && law->choices.n<=law->width;
}

QwStatus qx_begin(const QiAffine *law, QxBelief *out)
{
    if (!out || !valid(law)) return QW_ETYPE;
    *out=(QxBelief){0};
    for (unsigned i=0; i<law->width; i++) out->diff.v[out->diff.n++]=bit(i);
    return QW_OK;
}

bool qx_contains(const QxBelief *b, uint64_t state)
{
    return b && b->diff.n<=QX_WIDTH && !reduce(&b->diff,state^b->point);
}

static uint64_t image(const QiAffine *a, uint64_t x)
{
    uint64_t y=0;
    for (unsigned i=0; i<a->width; i++) if (x&bit(i)) y^=a->column[i];
    return y;
}

static unsigned value(uint64_t form, uint64_t point)
{
    return __builtin_parityll(form&(point|bit(QX_BIAS)));
}

unsigned qx_target(const QiAffine *law, const QxBelief *b)
{
    if (!valid(law) || !b || b->diff.n>law->width) return QX_UNKNOWN;
    for (unsigned i=0; i<b->diff.n; i++)
        if (__builtin_parityll(law->target&b->diff.v[i])) return QX_UNKNOWN;
    return value(law->target,b->point);
}

static void advance(const QiAffine *a, QxBelief *b, unsigned command)
{
    b->point=image(a,b->point)^a->column[QX_BIAS];
    QxSpace next={0};
    for (unsigned i=0; i<a->choices.n; i++) insert(&next,a->choices.v[i]);
    for (unsigned i=0; i<b->diff.n; i++) insert(&next,image(a,b->diff.v[i]));
    if (command==QX_UNKNOWN) insert(&next,a->column[QX_DRIVE]);
    else if (command) b->point^=a->column[QX_DRIVE];
    b->diff=next;
    b->step++;
}

/* Intersect the affine set with one measurement hyperplane. If the
 * sensor is constant on this set, only a matching reading is legal. */
static bool observe(const QiAffine *a, QxBelief *b, unsigned reading)
{
    if (reading==QX_UNKNOWN) return true;
    bool shift=value(a->reading,b->point)!=reading;
    uint64_t flip=0;
    for (unsigned i=0; i<b->diff.n; i++)
        if (__builtin_parityll(a->reading&b->diff.v[i])) { flip=b->diff.v[i]; break; }
    if (!flip) return !shift;
    if (shift) b->point^=flip;
    QxSpace keep={0};
    for (unsigned i=0; i<b->diff.n; i++) {
        uint64_t v=b->diff.v[i];
        if (__builtin_parityll(a->reading&v)) v^=flip;
        insert(&keep,v);
    }
    b->diff=keep;
    return true;
}

QwStatus qx_update(const QiAffine *a, QxBelief *b, bool step, unsigned command, unsigned reading)
{
    if (!valid(a) || !b || b->diff.n>a->width || command>QX_UNKNOWN || reading>QX_UNKNOWN ||
        (!step && command!=QX_UNKNOWN)) return QW_ETYPE;
    if (b->revision==UINT64_MAX || (step && b->step==UINT64_MAX)) return QW_ETIME;
    QxBelief candidate=*b;
    candidate.work+=1+b->diff.n;
    if (step) advance(a,&candidate,command);
    if (!observe(a,&candidate,reading)) return QW_ECONTRADICTION;
    candidate.revision++;
    *b=candidate;
    return QW_OK;
}

/* Each fixed recording policy gives a descending chain of spaces.
 * Actual values translate the set but cannot change its dimension. */
unsigned qx_horizon(const QiAffine *a, bool commands, bool readings, bool full)
{
    QxBelief b;
    if (qx_begin(a,&b)) return QX_NEVER;
    if (readings) observe(a,&b,value(a->reading,b.point));
    for (unsigned h=0; h<=a->width; h++) {
        if (full ? !b.diff.n : qx_target(a,&b)!=QX_UNKNOWN) return h;
        unsigned rank=b.diff.n;
        advance(a,&b,commands ? 0 : QX_UNKNOWN);
        if (readings) observe(a,&b,value(a->reading,b.point));
        if (rank==b.diff.n) return QX_NEVER;
    }
    return QX_NEVER;
}
