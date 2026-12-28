#include "observe/time_internal.h"
#include "quad/observe.h"
#include "front/front.h"
#include <stdlib.h>
#include <string.h>

typedef struct { int64_t cut; bool forced; } Hit;
typedef struct {
    uint64_t revision;
    int64_t at;
    QInterval range;
    uint32_t rate;
    QtPermit current;
    bool tentative;
} Path;

struct QtSchedule {
    const QIr *ir;
    Hit *hits;
    QtEvent *events;
    Path paths[];
};

const char *qt_verdict(QtVerdict v)
{
    static const char *const labels[]={"inconsistent","excluded","possible","forced"};
    return (unsigned)v<=QT_FORCED ? labels[v] : "invalid";
}

uint32_t qt_find(const QIr *ir, const char *name)
{
    if (ir && name) for (uint32_t i=0; i<ir->ntimelines; i++)
        if (!strcmp(ir->timelines[i].name,name)) return i;
    return QI_NONE;
}

static int64_t lower(int64_t a, int64_t b) { return a<b ? a : b; }
static int64_t upper(int64_t a, int64_t b) { return a>b ? a : b; }
static bool range(QInterval v) { return qi_valid(v) && v.lo>=-INT64_MAX/4 && v.hi<=INT64_MAX/4; }

/* In movement units the path can wait or travel at unit speed in
 * either direction. First restrict possible starting values by the
 * endpoint evidence. Then reserve the distance from the level to it. */
QwStatus qt_window(QInterval a, int64_t c, QInterval b, int64_t level, QtWindow *out)
{
    if (!out || !range(a) || !range(b) || level < -INT64_MAX/4 || level>INT64_MAX/4 ||
        c<0 || c>INT64_MAX/4) return QW_ETYPE;
    int64_t left=upper(a.lo,b.lo-c), right=lower(a.hi,b.hi+c);
    if (left>right) *out=(QtWindow){.verdict=QT_INCONSISTENT};
    else if (left>=level) *out=(QtWindow){.verdict=QT_FORCED};
    else {
        int64_t from=upper(0,level-right);
        int64_t through=c-upper(0,upper(b.lo-level,level-b.hi));
        *out=from>through ? (QtWindow){.verdict=QT_EXCLUDED} :
            (QtWindow){b.lo>=level ? QT_FORCED : QT_POSSIBLE,from,through};
    }
    return QW_OK;
}

QtSchedule *qt_new(const QIr *ir)
{
    QtSchedule *s=calloc(1,sizeof *s+ir->ntimelines*sizeof(Path));
    if (!s) return NULL;
    s->ir=ir;
    qf_arena_retain(ir->mem);
    s->hits=calloc(ir->nobservations+1,sizeof *s->hits);
    s->events=calloc(ir->nobservations+1,sizeof *s->events);
    if (!s->hits || !s->events) { qt_free(s); return NULL; }
    for (unsigned i=0; i<ir->ntimelines; i++) {
        s->paths[i].range=ir->timelines[i].initial;
        s->paths[i].rate=ir->timelines[i].rate;
    }
    for (unsigned i=0; i<ir->nobservations; i++) {
        const QiObservation *q=ir->observations+i;
        if (q->mode!=QI_CROSSING) continue;
        QInterval a=s->paths[q->owner].range;
        s->hits[i]=(Hit){upper(a.lo,q->threshold), a.lo>=q->threshold};
    }
    return s;
}

void qt_free(QtSchedule *s)
{
    if (!s) return;
    qf_arena_free(s->ir->mem);
    free(s->hits);
    free(s->events);
    free(s);
}

static bool question(const QtSchedule *s, unsigned i, unsigned id)
{
    return s->ir->observations[i].mode==QI_CROSSING && s->ir->observations[i].owner==id;
}

static QtVerdict past(const Path *p, Hit h)
{
    return h.forced ? QT_FORCED : h.cut<=p->range.hi ? QT_POSSIBLE : QT_EXCLUDED;
}

QwStatus qt_event(const QWorld *w, uint32_t i, QtEvent *out)
{
    const QtSchedule *s=qw_schedule(w);
    if (!s || !out || i>=s->ir->nobservations) return QW_ENAME;
    const QiObservation *q=s->ir->observations+i;
    if (q->mode!=QI_CROSSING) return QW_ETYPE;
    const Path *p=&s->paths[q->owner];
    if (p->at!=qw_now(w)) return QW_ETIME;
    if (p->tentative) {
        *out=s->events[i];
        out->permit=p->current;
    } else {
        *out=(QtEvent){.permit={q->owner,qw_lineage(w),p->revision,0,p->at,p->at},
                       .hit={.verdict=past(p,s->hits[i])},.divisor=1};
    }
    return QW_OK;
}

QwStatus qt_predict(QWorld *w, uint32_t id, int64_t end, const QInterval *endpoint, QtPermit *out)
{
    QtSchedule *s=qw_schedule(w);
    if (!s || !out || id>=s->ir->ntimelines) return QW_ENAME;
    Path *p=&s->paths[id];
    if (end<p->at || p->at!=qw_now(w) || p->revision==UINT64_MAX) return QW_ETIME;
    int64_t c;
    if (__builtin_mul_overflow(end-p->at,p->rate,&c) || c>INT64_MAX/4) return QW_ETIME;
    QInterval b=endpoint ? *endpoint : (QInterval){p->range.lo-c,p->range.hi+c};
    if (!range(b)) return QW_ETYPE;
    bool consistent=p->range.lo<=b.hi+c && p->range.hi>=b.lo-c;
    int64_t safe=consistent ? end : p->at;
    for (unsigned i=0; i<s->ir->nobservations; i++) if (question(s,i,id)) {
        int64_t level=s->ir->observations[i].threshold;
        QtEvent e={.tentative=true,.divisor=p->rate ? p->rate : 1};
        QwStatus st=qt_window(p->range,c,b,level,&e.hit);
        if (st) return st;
        s->events[i]=e;
        /* A tentative endpoint can narrow the answer. It cannot
         * authorize an irreversible advance. */
        if (p->range.hi>=level || past(p,s->hits[i])==QT_POSSIBLE) safe=p->at;
        else if (p->rate) safe=p->at+lower(safe-p->at,(level-p->range.hi-1)/p->rate);
    }
    p->tentative=true;
    p->current=(QtPermit){id,qw_lineage(w),++p->revision,p->at,end,safe};
    *out=p->current;
    return QW_OK;
}
