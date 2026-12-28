#include "observe/history.h"
#include <stdlib.h>
#include <string.h>

QpHistory *qp_ring(const QiRelation *law, unsigned capacity)
{
    if (!law || capacity > QP_HISTORY || !law->lanes || law->lanes > QP_LANES ||
        law->commands > QP_COMMANDS || law->readings > QP_SENSORS) return NULL;
    size_t bytes = sizeof(QpHistory) + capacity*sizeof(QpRecord);
    QpHistory *h = calloc(1,bytes);
    if (h) { h->law = law; h->capacity = capacity; h->bytes = bytes; }
    return h;
}

QpHistory *qp_history_new(const QiRelation *law)
{
    return law ? qp_ring(law,law->history) : NULL;
}

void qp_history_free(QpHistory *h)
{
    if (!h) return;
    for (uint32_t i = 0; i < h->capacity; i++) free(h->rows[i].data);
    free(h);
}

uint64_t qp_steps(const QpHistory *h) { return h->steps; }
uint64_t qp_first(const QpHistory *h) { return h->steps - h->used + 1; }
size_t qp_history_bytes(const QpHistory *h) { return h->bytes; }

static bool valid_bits(QpBits v, unsigned n)
{
    return v.known < (1u << n) && !(v.value & ~v.known);
}

bool qp_valid(const QiRelation *r, QpEvidence e)
{
    return valid_bits(e.command,r->commands) && valid_bits(e.reading,r->readings);
}

/* Store both the value and the mask. Never substitute a predictive
 * input class for raw evidence that a later edit may distinguish. */
static unsigned width(const QiRelation *r)
{
    unsigned n = r->commands + r->readings;
    return n <= 1 ? 2 : n == 2 ? 4 : n <= 4 ? 8 : 16;
}

static size_t packed_bytes(const QiRelation *r) { return (width(r)*r->lanes+7)/8; }

static size_t bytes(const QiRelation *r, const QpRecord *v)
{
    return v->packed ? packed_bytes(r) : v->count*sizeof(QpOverride);
}

static void store(const QiRelation *r, uint8_t *data, unsigned lane, QpEvidence e)
{
    unsigned c = r->commands, s = r->readings;
    unsigned v = e.command.value | (e.command.known << c) |
                 (e.reading.value << (2*c)) | (e.reading.known << (2*c+s));
    unsigned bits = width(r), i = lane*bits;
    data[i/8] |= (uint8_t)(v << (i%8));
    if (bits == 16) data[i/8+1] = (uint8_t)(v >> 8);
}

QwStatus qp_encode(const QiRelation *r, int64_t before, const QpInput *in, QpRecord *out)
{
    if (!in || in->count > r->lanes || (in->count && !in->overrides) || !qp_valid(r,in->base)) return QW_ETYPE;
    if (in->time <= before) return QW_ETIME;
    for (uint32_t j = 0; j < in->count; j++) {
        const QpOverride *p = in->overrides + j;
        if (p->lane >= r->lanes || (j && p[-1].lane >= p->lane) || !qp_valid(r,p->data)) return QW_ETYPE;
    }
    *out = (QpRecord){.before=before, .after=in->time, .base=in->base, .count=in->count};
    if (!in->count) return QW_OK;
    out->packed = packed_bytes(r) < in->count*sizeof(QpOverride);
    size_t size = bytes(r,out);
    out->data = calloc(1,size);
    if (!out->data) return QW_ENOMEM;
    if (out->packed) {
        unsigned j = 0;
        for (uint32_t i = 0; i < r->lanes; i++) {
            QpEvidence packet = j < in->count && in->overrides[j].lane == i ? in->overrides[j++].data : in->base;
            store(r,out->data,i,packet);
        }
    } else memcpy(out->data,in->overrides,size);
    return QW_OK;
}

QpEvidence qp_decode(const QiRelation *r, const QpRecord *row, uint32_t lane)
{
    if (!row->count) return row->base;
    if (row->packed) {
        const uint8_t *data = row->data;
        unsigned bits = width(r), i = lane*bits;
        unsigned v = data[i/8] >> (i%8);
        if (bits == 16) v |= (unsigned)data[i/8+1] << 8;
        unsigned c = r->commands, s = r->readings, a = (1u<<c)-1, b = (1u<<s)-1;
        return (QpEvidence){{v&a,(v>>c)&a},{(v>>(2*c))&b,(v>>(2*c+s))&b}};
    }
    const QpOverride *p = row->data;
    uint32_t lo = 0, hi = row->count;
    while (lo < hi) {
        uint32_t k = lo + (hi-lo)/2;
        if (p[k].lane < lane) lo = k + 1;
        else hi = k;
    }
    return lo < row->count && p[lo].lane == lane ? p[lo].data : row->base;
}

const QpRecord *qp_row(const QpHistory *h, uint64_t step)
{
    if (!h || step < qp_first(h) || step > h->steps || !h->capacity) return NULL;
    return &h->rows[(step-1)%h->capacity];
}

void qp_replace(QpHistory *h, uint64_t step, QpRecord row)
{
    QpRecord *dst = &h->rows[(step-1)%h->capacity];
    h->bytes -= bytes(h->law,dst);
    free(dst->data);
    *dst = row;
    h->bytes += bytes(h->law,dst);
}

void qp_accept(QpHistory *h, QpRecord row)
{
    h->steps++;
    h->now = row.after;
    if (h->used < h->capacity) h->used++;
    if (h->capacity) qp_replace(h,h->steps,row);
    else free(row.data);
}

QwStatus qp_append(QpHistory *h, const QpInput *in)
{
    if (!h) return QW_ENAME;
    QpRecord row;
    QwStatus st = qp_encode(h->law,h->now,in,&row);
    if (!st) qp_accept(h,row);
    return st;
}

QwStatus qp_event(const QpHistory *h, uint64_t step, uint32_t lane, QpEvent *out)
{
    if (!h || !out || lane >= h->law->lanes) return QW_ENAME;
    const QpRecord *row = qp_row(h,step);
    if (!row) return QW_ETIME;
    *out = (QpEvent){step,row->before,row->after,lane,qp_decode(h->law,row,lane)};
    return QW_OK;
}

QwStatus qp_between(const QpHistory *h, uint32_t lane, int64_t from, int64_t through,
                    bool (*visit)(const QpEvent *, void *), void *ctx)
{
    if (!h || !visit || lane >= h->law->lanes) return QW_ENAME;
    if (from < 0 || through > h->now || through < from) return QW_ETIME;
    const QpRecord *first = qp_row(h,qp_first(h));
    if (from < (first ? first->before : h->now)) return QW_ETIME;
    for (uint64_t j = qp_first(h); j <= h->steps; j++) {
        QpEvent event;
        QwStatus st = qp_event(h,j,lane,&event);
        if (st) return st;
        if (event.after > through) break;
        if (event.after > from && !visit(&event,ctx)) break;
    }
    return QW_OK;
}

QpHistory *qp_clone_history(const QpHistory *h)
{
    QpHistory *copy=qp_ring(h->law,h->capacity);
    if (!copy) return NULL;
    copy->steps=h->steps;
    copy->used=h->used;
    copy->now=h->now;
    for (unsigned i=0; i<h->capacity; i++) {
        const QpRecord *row=&h->rows[i];
        size_t size=bytes(h->law,row);
        copy->rows[i]=*row;
        if (!size) continue;
        copy->rows[i].data=malloc(size);
        if (!copy->rows[i].data) { qp_history_free(copy); return NULL; }
        memcpy(copy->rows[i].data,row->data,size);
        copy->bytes+=size;
    }
    return copy;
}
