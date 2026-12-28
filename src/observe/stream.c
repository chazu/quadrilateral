#include "observe/facts.h"
#include <stdlib.h>
#include <string.h>

struct QoReplica {
    const QIr *ir;
    uint64_t id, lineage, revision;
    int64_t time;
    QrelStore *relations;
    QoValue values[];
};

typedef struct { QoFrame frame; QoChange *storage; } Entry;
struct QoStream {
    QoReplica *head;
    size_t capacity;
    QoChange *pending;
    QoFrame replacement;
    bool scan;
    uint64_t stamp, starts, ends, switches, storage;
    Entry history[];
};

bool qo_equal(QoValue a, QoValue b)
{
    if (a.kind != b.kind || a.lifetime != b.lifetime) return false;
    if (a.unit != b.unit) return false;
    if (a.kind == QO_QUANTA) return a.quanta.lo == b.quanta.lo && a.quanta.hi == b.quanta.hi;
    if (a.kind == QO_DECIMAL) return qd_iv_eq(a.decimal, b.decimal);
    if (a.kind == QO_EVENT) {
        QtEvent x=a.event,y=b.event;
        return x.permit.lineage==y.permit.lineage && x.permit.revision==y.permit.revision &&
               x.hit.verdict==y.hit.verdict && x.hit.earliest==y.hit.earliest && x.hit.latest==y.hit.latest &&
               x.tentative==y.tentative && x.sealed==y.sealed && x.divisor==y.divisor &&
               x.permit.start==y.permit.start && x.permit.end==y.permit.end && x.permit.safe==y.permit.safe;
    }
    if (a.kind == QO_FORECAST) {
        QwForecast x=a.forecast,y=b.forecast;
        return x.revision==y.revision && x.lineage==y.lineage && x.producer==y.producer &&
               x.attachment==y.attachment && x.issued==y.issued && x.assumptions==y.assumptions &&
               x.window.horizon==y.window.horizon && x.window.event_lo==y.window.event_lo &&
               x.window.event_hi==y.window.event_hi;
    }
    if (a.kind == QO_NAME) return a.name && b.name && !strcmp(a.name, b.name);
    return a.kind == QO_ABSENT || a.truth == b.truth;
}

static bool valid(const QIr *ir, const QiObservation *q, QoValue v)
{
    if (v.kind == QO_ABSENT) return !v.lifetime;
    if (q->mode == QI_QUANTA) return v.kind == QO_QUANTA && v.unit == &ir->kinds[q->quantity] && qi_valid(v.quanta);
    if (q->mode == QI_DECIMAL) return v.kind == QO_DECIMAL && v.unit == &ir->kinds[q->quantity] && qd_iv_valid(v.decimal);
    if (v.unit) return false;
    if (q->mode == QI_CROSSING) return v.kind == QO_EVENT && v.event.permit.timeline == q->owner && v.event.divisor;
    if (q->mode == QI_FORECAST) return v.kind == QO_FORECAST && v.forecast.producer == q->owner && v.forecast.revision;
    if (q->mode == QI_MODEL_NAME || q->mode == QI_BINDING) {
        if (v.kind != QO_NAME || !v.name) return false;
        const QiPhen *p = &ir->phens[q->owner];
        const QiPort *port = q->mode == QI_BINDING ? &ir->ports[q->port] : NULL;
        if (port && port->state != QI_PORT_MODEL) return v.name == q->binding;
        for (uint32_t m = 0; m < p->nmodels; m++)
            if (v.name == (port ? port->targets[m] : p->models[m])) return true;
        return false;
    }
    return v.kind == QO_TRUTH && v.truth >= QO_FALSE && v.truth <= QO_UNKNOWN;
}

QoReplica *qo_replica(const QIr *ir, uint64_t id)
{
    if (!ir || !id) return NULL;
    size_t n = ir->nobservations;
    if (n > (SIZE_MAX - sizeof(QoReplica)) / sizeof(QoValue)) return NULL;
    QoReplica *r = calloc(1, sizeof *r + n * sizeof *r->values);
    if (r) {
        r->ir = ir;
        r->id = id;
        r->relations = qrel_new(ir->relations);
        if (ir->relations && !r->relations) { free(r); return NULL; }
    }
    return r;
}

void qo_release(QoReplica *r) { if (r) qrel_free(r->relations); free(r); }

int64_t qo_support(const QoReplica *r, uint32_t table, uint32_t key)
{
    return r ? qrel_support(r->relations,table,key) : 0;
}

uint64_t qo_revision(const QoReplica *r) { return r ? r->revision : 0; }

const QoValue *qo_at(const QoReplica *r, uint32_t index)
{
    return r && index < r->ir->nobservations ? &r->values[index] : NULL;
}

/* Check the whole packet before changing any field. A subscription
 * revision orders otherwise simultaneous changes of selection. */
QwStatus qo_apply(QoReplica *r, const QoFrame *f)
{
    if (!r || !f || f->ir != r->ir || f->subscription != r->id || !f->lineage ||
        f->count > r->ir->nobservations || (f->count && !f->changes)) return QW_ETYPE;
    if (f->revision <= r->revision || f->lineage < r->lineage || f->time < 0 ||
        (f->lineage == r->lineage && f->time < r->time)) return QW_ETIME;
    if (f->snapshot) {
        if (f->previous || f->rebranch) return QW_ESNAPSHOT;
    } else if (f->lineage != r->lineage + f->rebranch || f->previous != r->revision ||
               f->revision != f->previous + 1) return QW_ESNAPSHOT;
    for (uint32_t j = 0; j < f->count; j++) {
        const QoChange *c = &f->changes[j];
        if (c->field >= r->ir->nobservations || (j && c->field <= f->changes[j-1].field)) return QW_ENAME;
        const QiObservation *q = &r->ir->observations[c->field];
        if (!valid(r->ir, q, c->remove) || !valid(r->ir, q, c->add) || qo_equal(c->remove, c->add)) return QW_ETYPE;
        if (f->snapshot ? c->remove.kind != QO_ABSENT : !qo_equal(c->remove, r->values[c->field]))
            return QW_ESNAPSHOT;
    }
    QwStatus status=qrel_validate(r->relations,&f->relations,f->snapshot);
    if (status) return status;
    qrel_accept(r->relations,&f->relations,f->snapshot);
    if (f->snapshot) memset(r->values, 0, r->ir->nobservations * sizeof *r->values);
    for (uint32_t j = 0; j < f->count; j++) r->values[f->changes[j].field] = f->changes[j].add;
    r->revision = f->revision;
    r->lineage = f->lineage;
    r->time = f->time;
    return QW_OK;
}

QoStream *qo_subscribe(const QIr *ir, uint64_t id, size_t capacity)
{
    if (!ir || !capacity || capacity > (SIZE_MAX - sizeof(QoStream)) / sizeof(Entry)) return NULL;
    QoStream *s = calloc(1, sizeof *s + capacity * sizeof(Entry));
    if (!s) return NULL;
    s->head = qo_replica(ir, id);
    s->pending = calloc(ir->nobservations ? ir->nobservations : 1, sizeof *s->pending);
    if (!s->head || !s->pending) { qo_unsubscribe(s); return NULL; }
    s->capacity = capacity;
    return s;
}

void qo_unsubscribe(QoStream *s)
{
    if (!s) return;
    for (size_t i = 0; i < s->capacity; i++) {
        free(s->history[i].storage);
        qrel_dispose(&s->history[i].frame.relations);
    }
    qrel_dispose(&s->replacement.relations);
    free(s->pending);
    qo_release(s->head);
    free(s);
}

void qo_force_scan(QoStream *s, bool on) { s->scan = on; }

size_t qo_storage(const QoStream *s)
{
    size_t n = s->head->ir->nobservations;
    size_t bytes = sizeof *s + s->capacity * sizeof(Entry) + sizeof(QoReplica)
                 + n * sizeof(QoValue) + (n ? n : 1) * sizeof(QoChange);
    bytes += qrel_bytes(s->head->relations) + s->replacement.relations.count*sizeof(QrelChange);
    for (size_t i = 0; i < s->capacity; i++) {
        bytes += s->history[i].frame.count * sizeof(QoChange);
        bytes += s->history[i].frame.relations.count * sizeof(QrelChange);
    }
    return bytes;
}

static bool expired(const QoStream *s, const QWorld *w, const QiObservation *q)
{
    if (s->scan || q->refresh || s->storage != qw_storage_generation(w)) return true;
    if (q->structural && (qw_switches(w) != s->switches || qw_starts(w) != s->starts || qw_ends(w) != s->ends))
        return true;
    const QNet *net = qw_network(w);
    if (qn_stamp(net) < s->stamp) return true;
    for (uint32_t j = 0; j < q->ndependencies; j++)
        if (qn_changed(net, q->dependencies[j]) > s->stamp) return true;
    return false;
}

QwStatus qo_sample(QoStream *s, const QWorld *w, const bool *demand, const QoFrame **out)
{
    if (!s || !w || !out) return QW_ENAME;
    if (!qn_settled(qw_network(w))) return QW_EINAPPLICABLE;
    QoReplica *r = s->head;
    if (r->revision == UINT64_MAX) return QW_ETIME;
    bool reset = r->lineage != qw_lineage(w);
    QoFrame f = { .ir = r->ir, .subscription = r->id, .lineage = qw_lineage(w), .time = qw_now(w),
                  .previous = reset ? 0 : r->revision, .revision = r->revision + 1, .snapshot = reset,
                  .changes = s->pending };
    for (uint32_t i = 0; i < r->ir->nobservations; i++) {
        QoValue fresh = { 0 };
        if (!demand || demand[i]) {
            if (!reset && r->values[i].kind != QO_ABSENT) {
                if (!expired(s, w, &r->ir->observations[i])) continue;
                f.invalidations++;
            }
            QwStatus st = qo_read(r->ir, w, i, &fresh);
            if (st) return st;
            f.reads++;
        }
        QoValue old = f.snapshot ? (QoValue){0} : r->values[i];
        if (!qo_equal(old, fresh)) s->pending[f.count++] = (QoChange){i, old, fresh};
    }
    Entry *slot = &s->history[r->revision % s->capacity];
    QoChange *rows = f.count ? malloc(f.count * sizeof *rows) : NULL;
    if (f.count && !rows) return QW_ENOMEM;
    QwStatus st = qrel_sample(r->relations,r->values,&f,!reset && f.time>r->time,&f.relations);
    if (!st) st = qo_apply(r, &f);
    if (st) { qrel_dispose(&f.relations); free(rows); return st; }
    if (f.count) memcpy(rows, f.changes, f.count * sizeof *rows);
    qrel_dispose(&slot->frame.relations);
    free(slot->storage);
    slot->storage = rows;
    f.changes = rows;
    slot->frame = f;
    s->stamp = qn_stamp(qw_network(w));
    s->storage = qw_storage_generation(w);
    s->switches = qw_switches(w);
    s->starts = qw_starts(w);
    s->ends = qw_ends(w);
    *out = &slot->frame;
    return QW_OK;
}

QwStatus qo_follow(QoStream *s, const QoReplica *reader, const QoFrame **out)
{
    if (!s || !reader || !out) return QW_ENAME;
    QoReplica *r = s->head;
    if (r->id != reader->id || r->ir != reader->ir) return QW_ETYPE;
    if (reader->revision > r->revision || reader->lineage > r->lineage) return QW_ETIME;
    *out = NULL;
    if (reader->revision == r->revision) return QW_OK;
    const QoFrame *f = &s->history[reader->revision % s->capacity].frame;
    if (f->revision == reader->revision + 1 && f->lineage == r->lineage &&
        (reader->lineage == r->lineage || f->snapshot)) {
        *out = f;
        return QW_OK;
    }
    /* The previous branch or an expired prefix must never be spliced
     * into the new branch. Return the latest published view as a unit. */
    qrel_dispose(&s->replacement.relations);
    s->replacement = (QoFrame){ .ir = r->ir, .subscription = r->id, .lineage = r->lineage,
        .revision = r->revision, .snapshot = true, .time = r->time, .changes = s->pending };
    for (uint32_t i = 0; i < r->ir->nobservations; i++)
        if (r->values[i].kind != QO_ABSENT)
            s->pending[s->replacement.count++] = (QoChange){ .field = i, .add = r->values[i] };
    QwStatus st = qrel_snapshot(r->relations, &s->replacement.relations);
    if (st) return st;
    *out = &s->replacement;
    return QW_OK;
}
