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
    uint64_t records, sealed;
    QInterval anchor;
    int64_t anchor_time, sealed_time;
    QtRecord *log;
} Path;

struct QtSchedule {
    const QIr *ir;
    bool sampling;
    uint32_t sample_id;
    int64_t sample_time;
    QInterval sample_value;
    Hit *hits, *prefix;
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
    s->prefix=calloc(ir->nobservations+1,sizeof *s->prefix);
    if (!s->hits || !s->events || !s->prefix) { qt_free(s); return NULL; }
    for (unsigned i=0; i<ir->ntimelines; i++) {
        s->paths[i].range=s->paths[i].anchor=ir->timelines[i].initial;
        s->paths[i].sealed_time=-1;
        if (ir->timelines[i].history) {
            s->paths[i].log=calloc(ir->timelines[i].history,sizeof(QtRecord));
            if (!s->paths[i].log) { qt_free(s); return NULL; }
        }
        s->paths[i].rate=ir->timelines[i].rate;
    }
    for (unsigned i=0; i<ir->nobservations; i++) {
        const QiObservation *q=ir->observations+i;
        if (q->mode!=QI_CROSSING) continue;
        QInterval a=s->paths[q->owner].range;
        s->prefix[i]=s->hits[i]=(Hit){upper(a.lo,q->threshold), a.lo>=q->threshold};
    }
    return s;
}

void qt_free(QtSchedule *s)
{
    if (!s) return;
    for (unsigned i=0; i<s->ir->ntimelines; i++) free(s->paths[i].log);
    free(s->prefix);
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

static bool apply(const QtSchedule *s, uint32_t id, Path *p, Hit *hits, QtRecord e)
{
    if (e.movement<0 || e.movement>INT64_MAX/4 || e.time<p->at) return false;
    QInterval next={p->range.lo-e.movement,p->range.hi+e.movement};
    if (!range(next)) return false;
    if (e.measured) {
        if (!range(e.value) || e.value.lo>next.hi || e.value.hi<next.lo) return false;
        next=e.value;
    }
    extend(s,id,p,hits,e.time,e.movement,next);
    return true;
}

static void append(QtSchedule *s, uint32_t id, Path *p, int64_t at, int64_t c, bool measured, QInterval x)
{
    unsigned n=s->ir->timelines[id].history;
    if (n && p->records>=n) {
        Path before={.range=p->anchor,.at=p->anchor_time};
        QtRecord old=p->log[p->records%n];
        apply(s,id,&before,s->prefix,old);
        p->anchor_time=before.at;
        p->anchor=before.range;
    }
    p->records++;
    if (n) p->log[(p->records-1)%n]=(QtRecord){p->records,at,c,measured,measured ? x : qi_point(0)};
    extend(s,id,p,s->hits,at,c,x);
    if (!n) {
        p->anchor_time=p->at;
        p->anchor=p->range;
        for (unsigned i=0; i<s->ir->nobservations; i++) if (question(s,i,id)) s->prefix[i]=s->hits[i];
    }
}

size_t qt_storage(const QWorld *w)
{
    const QtSchedule *s=w ? qw_schedule(w) : NULL;
    if (!s) return 0;
    size_t bytes=sizeof *s+s->ir->ntimelines*sizeof(Path)+
        (s->ir->nobservations+1)*(sizeof(QtEvent)+2*sizeof(Hit));
    for (unsigned i=0; i<s->ir->ntimelines; i++) bytes+=s->ir->timelines[i].history*sizeof(QtRecord);
    return bytes;
}

uint64_t qt_records(const QWorld *w, uint32_t id)
{
    const QtSchedule *s=qw_schedule(w);
    return s && id<s->ir->ntimelines ? s->paths[id].records : 0;
}

QwStatus qt_record(const QWorld *w, uint32_t id, uint64_t index, QtRecord *out)
{
    const QtSchedule *s=qw_schedule(w);
    if (!s || !out || id>=s->ir->ntimelines) return QW_ENAME;
    const Path *p=s->paths+id;
    uint32_t n=s->ir->timelines[id].history;
    if (!index || index>p->records || p->records-index>=n) return QW_ETIME;
    *out=p->log[(index-1)%n];
    return QW_OK;
}

QwStatus qt_correct(QWorld *w, uint32_t id, uint64_t index, const QInterval *v)
{
    QtRecord edit;
    QwStatus status=qt_record(w,id,index,&edit);
    if (status) return status;
    QtSchedule *s=qw_schedule(w);
    Path *p=&s->paths[id];
    if (index<=p->sealed || p->revision==UINT64_MAX) return QW_ETIME;
    if (v && !range(*v)) return QW_ETYPE;
    edit.measured=v!=NULL;
    edit.value=v ? *v : qi_point(0);
    uint32_t n=s->ir->timelines[id].history;
    size_t bytes=(s->ir->nobservations+1)*sizeof(Hit);
    Hit *trial=malloc(bytes);
    if (!trial) return QW_ENOMEM;
    memcpy(trial,s->prefix,bytes);
    Path fresh={.range=p->anchor,.at=p->anchor_time};
    for (uint64_t i=p->records>n ? p->records-n : 0; i<p->records; i++) {
        QtRecord record=i+1==index ? edit : p->log[i%n];
        if (!apply(s,id,&fresh,trial,record)) { free(trial); return QW_ECONTRADICTION; }
    }
    for (unsigned i=0; i<s->ir->nobservations; i++) if (question(s,i,id)) s->hits[i]=trial[i];
    free(trial);
    p->range=fresh.range;
    p->log[(index-1)%n]=edit;
    revoke(p);
    return QW_OK;
}

QwStatus qt_seal(QWorld *w, uint32_t id)
{
    QtSchedule *s=qw_schedule(w);
    if (!s || id>=s->ir->ntimelines) return QW_ENAME;
    Path *p=&s->paths[id];
    if (p->revision==UINT64_MAX) return QW_ETIME;
    for (unsigned j=0; j<s->ir->nobservations; j++) if (question(s,j,id) && past(p,s->hits[j])==QT_POSSIBLE)
        return QW_EINAPPLICABLE;
    p->sealed=p->records;
    p->sealed_time=p->at;
    revoke(p);
    return QW_OK;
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
        append(s,i,p,qw_now(w),c,s->sampling && s->sample_id==i && s->sample_time==qw_now(w),value);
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
    if (!range(value) || at<=p->sealed_time || at<p->at || p->revision==UINT64_MAX || s->sampling ||
        (p->pending && at>p->rates[0].at) || __builtin_mul_overflow(at-p->at,p->rate,&c) ||
        c>INT64_MAX/4) return QW_ETIME;
    if (value.hi<p->range.lo-c || value.lo>p->range.hi+c) return QW_ECONTRADICTION;
    if (at==p->at) {
        append(s,id,p,at,0,true,value);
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
                       .hit={.verdict=past(p,s->hits[i])},.divisor=1,.sealed=p->sealed_time==p->at};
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

static uint64_t identifier(const char *s) { return s ? qr_name_hash(s,strlen(s)) : 0; }

/* The world supplies its portable integer encoding. Only the compacted
 * prefix and the retained suffix are needed to reconstruct current hits.
 * Forecast permissions do not survive a restore. */
void qt_save(const QtSchedule *s, void (*put)(void *,uint64_t), void *ctx, bool delivery)
{
    const QIr *ir=s->ir;
    put(ctx,ir->ntimelines);
    for (unsigned i=0; i<ir->ntimelines; i++) {
        const QiTimeline *law=ir->timelines+i;
        const Path *p=s->paths+i;
        put(ctx,identifier(law->name)); put(ctx,identifier(law->watch));
        put(ctx,law->initial.lo); put(ctx,law->initial.hi); put(ctx,law->rate); put(ctx,law->history); put(ctx,law->ahead);
        if (delivery) put(ctx,p->revision);
        put(ctx,p->anchor_time); put(ctx,p->anchor.lo); put(ctx,p->anchor.hi);
        put(ctx,p->rate); put(ctx,p->records); put(ctx,p->sealed); put(ctx,p->sealed_time);
        for (unsigned j=0; j<ir->nobservations; j++) if (question(s,j,i)) {
            put(ctx,identifier(ir->observations[j].name));
            put(ctx,ir->observations[j].threshold);
            put(ctx,s->prefix[j].cut); put(ctx,s->prefix[j].forced);
        }
        unsigned n=law->history;
        for (uint64_t j=p->records>n ? p->records-n : 0; j<p->records; j++) {
            const QtRecord *e=p->log+j%n;
            put(ctx,e->time); put(ctx,e->movement); put(ctx,e->measured);
            put(ctx,e->value.lo); put(ctx,e->value.hi);
        }
        put(ctx,p->pending);
        for (unsigned j=0; j<p->pending; j++) {
            put(ctx,p->rates[j].at);
            put(ctx,p->rates[j].rate);
        }
    }
}

QtSchedule *qt_restore(const QtSchedule *program, uint64_t (*get)(void *), void *ctx, int64_t now)
{
    const QIr *ir=program->ir;
    if (get(ctx)!=ir->ntimelines) return NULL;
    QtSchedule *s=qt_new(ir);
    if (!s) return NULL;
    for (unsigned i=0; i<ir->ntimelines; i++) {
        const QiTimeline *law=ir->timelines+i;
        Path *p=s->paths+i;
        if (get(ctx)!=identifier(law->name) || get(ctx)!=identifier(law->watch) ||
            (int64_t)get(ctx)!=law->initial.lo || (int64_t)get(ctx)!=law->initial.hi ||
            get(ctx)!=law->rate || get(ctx)!=law->history || get(ctx)!=law->ahead) goto bad;
        p->revision=get(ctx);
        p->at=p->anchor_time=(int64_t)get(ctx);
        p->anchor.lo=(int64_t)get(ctx);
        p->anchor.hi=(int64_t)get(ctx);
        p->range=p->anchor;
        uint64_t rate=get(ctx);
        p->records=get(ctx);
        p->sealed=get(ctx);
        p->sealed_time=(int64_t)get(ctx);
        if (p->revision==UINT64_MAX || p->records>p->revision || p->sealed>p->records ||
            p->at<0 || p->at>now || p->sealed_time < -1 || p->sealed_time>now ||
            rate>1000000 || !range(p->range)) goto bad;
        p->rate=(uint32_t)rate;
        for (unsigned j=0; j<ir->nobservations; j++) if (question(s,j,i)) {
            if (get(ctx)!=identifier(ir->observations[j].name) ||
                (int64_t)get(ctx)!=ir->observations[j].threshold) goto bad;
            int64_t cut=(int64_t)get(ctx);
            uint64_t forced=get(ctx);
            if (cut<p->anchor.lo || cut>INT64_MAX/4+1 || forced>1) goto bad;
            s->prefix[j]=s->hits[j]=(Hit){cut,!!forced};
        }
        unsigned n=law->history;
        for (uint64_t j=p->records>n ? p->records-n : 0; j<p->records; j++) {
            QtRecord *e=p->log+j%n;
            e->index=j+1;
            e->time=(int64_t)get(ctx);
            e->movement=(int64_t)get(ctx);
            uint64_t measured=get(ctx);
            e->measured=!!measured;
            e->value.lo=(int64_t)get(ctx);
            e->value.hi=(int64_t)get(ctx);
            if (measured>1 || e->time>now || e->time<p->at || (e->time==p->at && e->movement) ||
                !apply(s,i,p,s->hits,*e)) goto bad;
        }
        uint64_t pending=get(ctx);
        if (pending>MAX_RATES || p->at!=now) goto bad;
        p->pending=(unsigned)pending;
        for (unsigned j=0; j<p->pending; j++) {
            int64_t at=(int64_t)get(ctx);
            rate=get(ctx);
            if (rate>1000000 || at<=(j ? p->rates[j-1].at : now)) goto bad;
            p->rates[j]=(Rate){at,(uint32_t)rate};
        }
    }
    return s;
bad:
    qt_free(s);
    return NULL;
}
