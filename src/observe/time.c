#include "observe/time_internal.h"
#include "quad/observe.h"
#include "front/front.h"
#include <stdlib.h>
#include <string.h>

typedef struct { int64_t cut; bool forced; } Hit;
typedef struct { int64_t at; uint32_t rate; } Rate;
enum { MAX_RATES=64 };
typedef struct {
    uint64_t revision;
    int64_t at;
    QInterval range;
    uint32_t rate;
    QtPermit current;
    bool tentative, consistent;
    uint64_t stamp, starts, ends, switches;
    QoValue watched;
    unsigned pending;
    Rate rates[MAX_RATES];
} Path;

struct QtSchedule {
    const QIr *ir;
    bool sampling;
    uint32_t sample_id;
    int64_t sample_time;
    QInterval sample_value;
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

static void revoke(Path *p)
{
    if (p->revision!=UINT64_MAX) p->revision++;
    p->tentative=false;
}

static bool assumption(const QWorld *w, const QtSchedule *s, unsigned id)
{
    uint32_t which=s->ir->timelines[id].dependency;
    if (which==QI_NONE) return true;
    const QiObservation *q=s->ir->observations+which;
    const Path *p=s->paths+id;
    if (q->structural && (p->switches!=qw_switches(w) ||
        p->starts!=qw_starts(w) || p->ends!=qw_ends(w))) return false;
    for (unsigned i=0; i<q->ndependencies; i++)
        if (qn_changed(qw_network(w),q->dependencies[i])>p->stamp) return false;
    QoValue value;
    return !qo_read(s->ir,w,which,&value) && qo_equal(value,p->watched);
}

void qt_invalidate(QWorld *w)
{
    QtSchedule *s=qw_schedule(w);
    if (!s) return;
    for (unsigned i=0; i<s->ir->ntimelines; i++)
        if (s->paths[i].tentative && !assumption(w,s,i)) revoke(&s->paths[i]);
}

QwStatus qt_range(const QWorld *w, uint32_t id, QInterval *out, uint32_t *rate)
{
    const QtSchedule *s=qw_schedule(w);
    if (!s || !out || id>=s->ir->ntimelines) return QW_ENAME;
    *out=s->paths[id].range;
    if (rate) *rate=s->paths[id].rate;
    return QW_OK;
}

QwStatus qt_announce(QWorld *w, uint32_t id, int64_t at, uint32_t rate)
{
    QtSchedule *s=qw_schedule(w);
    if (!s || id>=s->ir->ntimelines) return QW_ENAME;
    Path *p=s->paths+id;
    if (at<p->at || rate>1000000 || p->revision==UINT64_MAX) return QW_ETIME;
    if (at==p->at) p->rate=rate;
    else {
        unsigned k=0;
        while (k<p->pending && p->rates[k].at<at) k++;
        if (k==p->pending || p->rates[k].at!=at) {
            if (p->pending==MAX_RATES) return QW_EINAPPLICABLE;
            memmove(p->rates+k+1,p->rates+k,(p->pending-k)*sizeof(Rate));
            p->pending++;
        }
        p->rates[k]=(Rate){at,rate};
    }
    revoke(p);
    return QW_OK;
}

bool qt_valid(const QWorld *w, const QtPermit *v)
{
    const QtSchedule *s=qw_schedule(w);
    if (!s || !v || v->timeline>=s->ir->ntimelines) return false;
    const Path *p=s->paths+v->timeline;
    return p->tentative && p->consistent && v->lineage==qw_lineage(w) && v->revision==p->revision &&
           v->start==qw_now(w) && v->start==p->at && v->end==p->current.end && v->safe==p->current.safe &&
           assumption(w,s,v->timeline);
}

QwStatus qt_latest(const QWorld *w, uint32_t id, QtPermit *out)
{
    const QtSchedule *s=qw_schedule(w);
    if (!s || !out || id>=s->ir->ntimelines) return QW_ENAME;
    if (!qt_valid(w,&s->paths[id].current)) return QW_EINAPPLICABLE;
    *out=s->paths[id].current;
    return QW_OK;
}

const char *qt_reason(QtReason reason)
{
    static const char *const names[]={"request","scheduled input","possible hit","unresolved hit",
                                       "kernel horizon","kernel event"};
    return (unsigned)reason<=QT_KERNEL_EVENT ? names[reason] : "unknown";
}

/* Scheduling never relies on a conditional endpoint. The last safe
 * integer tick must precede the earliest possible contact strictly. */
static void limits(const QtSchedule *s, QtLimit *limit)
{
    if (!s) return;
    for (unsigned i=0; i<s->ir->ntimelines; i++) {
        const Path *p=s->paths+i;
        if (p->pending && p->rates[0].at<limit->time)
            *limit=(QtLimit){p->rates[0].at,QT_RATE_CHANGE,i,QI_NONE,QI_NONE};
        if (s->sampling && s->sample_id==i) continue;
        for (unsigned j=0; j<s->ir->nobservations; j++) if (question(s,j,i)) {
            int64_t level=s->ir->observations[j].threshold;
            if (level<=p->range.hi || past(p,s->hits[j])==QT_POSSIBLE) {
                if (p->at<limit->time) *limit=(QtLimit){p->at,QT_UNRESOLVED,i,j,QI_NONE};
            } else if (p->rate) {
                int64_t ticks=(level-p->range.hi-1)/p->rate;
                if (ticks<limit->time-p->at)
                    *limit=(QtLimit){p->at+ticks,QT_POSSIBLE_HIT,i,j,QI_NONE};
            }
        }
    }
}

QwStatus qt_limit(QWorld *w, int64_t until, QtLimit *out)
{
    if (!w || !out || until<qw_now(w)) return QW_ETIME;
    if (!qn_settled(qw_network(w))) return QW_EINAPPLICABLE;
    *out=(QtLimit){until,QT_REQUEST,QI_NONE,QI_NONE,QI_NONE};
    QwStatus st=qw_kernel_limit(w,out);
    if (!st) limits(qw_schedule(w),out);
    return st;
}

QwStatus qt_advance(QWorld *w, const QtPermit *v, int64_t until)
{
    if (!qt_valid(w,v)) return QW_EINAPPLICABLE;
    if (until<=v->start || until>v->safe) return QW_ETIME;
    QtLimit limit;
    QwStatus st=qt_limit(w,until,&limit);
    if (st) return st;
    if (limit.time<until || !qt_valid(w,v)) return QW_EINAPPLICABLE;
    return qw_run(w,until);
}

QwStatus qt_boundary(QWorld *w, int64_t *end)
{
    QtSchedule *s=qw_schedule(w);
    if (!s) return QW_OK;
    QtLimit limit={.time=*end};
    limits(s,&limit);
    *end=limit.time;
    if (*end<=qw_now(w)) return QW_EINAPPLICABLE;
    for (unsigned i=0; i<s->ir->ntimelines; i++) {
        const Path *p=&s->paths[i];
        int64_t c;
        if (*end<=p->at || p->revision==UINT64_MAX ||
            __builtin_mul_overflow(*end-p->at,p->rate,&c) || c>INT64_MAX/4 ||
            !range((QInterval){p->range.lo-c,p->range.hi+c})) return QW_ETIME;
    }
    return QW_OK;
}

/* Store the least current endpoint compatible with an earlier hit.
 * Paths that rise to the level and return compete with previous hits. */
static void extend(const QtSchedule *s, unsigned id, Path *p, Hit *hits,
                   int64_t at, int64_t c, QInterval endpoint)
{
    int64_t lo=upper(endpoint.lo,p->range.lo-c), hi=lower(endpoint.hi,p->range.hi+c);
    for (uint32_t i=0; i<s->ir->nobservations; i++) if (question(s,i,id)) {
        int64_t level=s->ir->observations[i].threshold;
        int64_t cut=upper(level,2*level-p->range.hi)-c;
        if (hits[i].cut<=p->range.hi) cut=lower(cut,hits[i].cut-c);
        hits[i].cut=lower(hi+1,upper(lo,cut));
        hits[i].forced|=lo>=level;
    }
    p->range=(QInterval){lo,hi};
    p->at=at;
}

void qt_arrive(QWorld *w)
{
    QtSchedule *s=qw_schedule(w);
    if (!s) return;
    for (unsigned i=0; i<s->ir->ntimelines; i++) {
        Path *p=s->paths+i;
        int64_t c=(qw_now(w)-p->at)*p->rate;
        QInterval value=s->sampling && s->sample_id==i && s->sample_time==qw_now(w) ?
            s->sample_value : (QInterval){p->range.lo-c,p->range.hi+c};
        extend(s,i,p,s->hits,qw_now(w),c,value);
        if (p->pending && p->rates[0].at==p->at) {
            p->rate=p->rates[0].rate;
            p->pending--;
            memmove(p->rates,p->rates+1,p->pending*sizeof(Rate));
        }
        revoke(p);
    }
}

QwStatus qt_sample(QWorld *w, uint32_t id, int64_t at, QInterval value)
{
    QtSchedule *s=qw_schedule(w);
    if (!s || id>=s->ir->ntimelines) return QW_ENAME;
    Path *p=&s->paths[id];
    int64_t c;
    if (!range(value) || at<p->at || p->revision==UINT64_MAX || s->sampling ||
        (p->pending && at>p->rates[0].at) || __builtin_mul_overflow(at-p->at,p->rate,&c) ||
        c>INT64_MAX/4) return QW_ETIME;
    if (value.hi<p->range.lo-c || value.lo>p->range.hi+c) return QW_ECONTRADICTION;
    if (at==p->at) {
        extend(s,id,p,s->hits,at,0,value);
        revoke(p);
        return QW_OK;
    }
    s->sampling=true;
    s->sample_id=id;
    s->sample_time=at;
    s->sample_value=value;
    QwStatus st=qw_run(w,at);
    s->sampling=false;
    return st;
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
    if (p->pending && end>p->rates[0].at) {
        if (endpoint) return QW_ETIME;
        end=p->rates[0].at;
    }
    uint32_t watch=s->ir->timelines[id].dependency;
    QoValue watched={0};
    if (watch!=QI_NONE && (qo_read(s->ir,w,watch,&watched) || watched.kind==QO_ABSENT))
        return QW_EINAPPLICABLE;
    int64_t c;
    if (__builtin_mul_overflow(end-p->at,p->rate,&c) || c>INT64_MAX/4) return QW_ETIME;
    QInterval b=endpoint ? *endpoint : (QInterval){p->range.lo-c,p->range.hi+c};
    if (!range(b)) return QW_ETYPE;
    bool consistent=p->range.lo<=b.hi+c && p->range.hi>=b.lo-c;
    QtLimit limit;
    QwStatus status=qt_limit(w,end,&limit);
    if (status) return status;
    int64_t safe=consistent ? limit.time : p->at;
    for (unsigned i=0; i<s->ir->nobservations; i++) if (question(s,i,id)) {
        int64_t level=s->ir->observations[i].threshold;
        QtEvent e={.tentative=true,.divisor=p->rate ? p->rate : 1};
        QwStatus st=qt_window(p->range,c,b,level,&e.hit);
        if (st) return st;
        s->events[i]=e;
    }
    p->stamp=qn_stamp(qw_network(w));
    p->watched=watched;
    p->starts=qw_starts(w);
    p->ends=qw_ends(w);
    p->switches=qw_switches(w);
    p->consistent=consistent;
    p->tentative=true;
    p->current=(QtPermit){id,qw_lineage(w),++p->revision,p->at,end,safe};
    *out=p->current;
    return QW_OK;
}
