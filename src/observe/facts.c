#include "observe/facts.h"
#include <stdlib.h>
#include <string.h>

static uint32_t lookup(const QiRelations *s, const char *v)
{
    unsigned a=0,b=s->size;
    while (a<b) {
        unsigned j=a+(b-a)/2;
        int cmp=strcmp(s->names[j],v);
        if (!cmp) return j;
        if (cmp<0) a=j+1;
        else b=j;
    }
    return QI_NONE;
}

uint32_t qrel_key(const QiRelations *s, const char *a, const char *b)
{
    if (!s || !a || !b) return QI_NONE;
    unsigned x=lookup(s,a), y=lookup(s,b);
    return x==QI_NONE || y==QI_NONE ? QI_NONE : x*s->size+y;
}

const char *qrel_table(const QiRelations *s, uint32_t t)
{
    if (!s || t>=s->tables) return NULL;
    return t ? s->rules[t-1].name : "facts";
}

uint32_t qrel_find(const QiRelations *s, const char *name)
{
    if (s && name) for (uint32_t t=0; t<s->tables; t++)
        if (!strcmp(name,qrel_table(s,t))) return t;
    return QI_NONE;
}

static uint32_t cells(const QiRelations *s) { return s->tables*s->keys; }

QrelStore *qrel_new(const QiRelations *schema)
{
    if (!schema) return NULL;
    QrelStore *s=calloc(1,sizeof *s);
    if (!s) return NULL;
    s->schema=schema;
    s->counts=calloc(cells(schema),sizeof *s->counts);
    if (!s->counts) { free(s); return NULL; }
    return s;
}

void qrel_free(QrelStore *s)
{
    if (s) { qrel_dispose(&s->last); free(s->counts); free(s); }
}

size_t qrel_bytes(const QrelStore *s)
{
    return s ? sizeof *s+cells(s->schema)*sizeof *s->counts+s->last.count*sizeof(QrelChange) : 0;
}

int64_t qrel_support(const QrelStore *s, uint32_t t, uint32_t key)
{
    if (!s || t>=s->schema->tables || key>=s->schema->keys) return 0;
    return s->counts[t*s->schema->keys+key];
}

QwStatus qrel_validate(const QrelStore *s, const QrelFrame *f, bool snapshot)
{
    if (!f->count) return QW_OK;
    if (!s || !f->changes || f->count>cells(s->schema)) return QW_ETYPE;
    uint32_t last=0;
    for (unsigned i=0; i<f->count; i++) {
        const QrelChange *row=f->changes+i;
        if (row->table>=s->schema->tables || row->key>=s->schema->keys || !row->delta) return QW_ETYPE;
        uint32_t pos=row->table*s->schema->keys+row->key;
        if (i && last>=pos) return QW_ETYPE;
        int64_t old=snapshot ? 0 : s->counts[pos];
        if (row->delta < -old || row->delta > INT64_MAX-old) return QW_ECONTRADICTION;
        last=pos;
    }
    return QW_OK;
}

void qrel_accept(QrelStore *s, const QrelFrame *f, bool snapshot)
{
    if (!s) return;
    s->step=f->step;
    if (snapshot) memset(s->counts,0,cells(s->schema)*sizeof *s->counts);
    for (unsigned i=0; i<f->count; i++) {
        const QrelChange *row=f->changes+i;
        s->counts[row->table*s->schema->keys+row->key]+=row->delta;
    }
}

static QwStatus changes(const QiRelations *s, const int64_t *fresh, const int64_t *old, QrelFrame *result)
{
    unsigned n=0;
    for (unsigned i=0; i<cells(s); i++) n+=fresh[i]!=(old ? old[i] : 0);
    QrelChange *out=n ? malloc(n*sizeof *out) : NULL;
    if (n && !out) return QW_ENOMEM;
    result->count=n;
    result->changes=out;
    for (unsigned i=0,j=0; i<cells(s); i++) {
        int64_t diff=fresh[i]-(old ? old[i] : 0);
        if (diff) out[j++]=(QrelChange){i/s->keys,i%s->keys,diff};
    }
    return QW_OK;
}

QwStatus qrel_snapshot(const QrelStore *s, QrelFrame *out)
{
    if (s) out->step=s->step;
    return s ? changes(s->schema,s->counts,NULL,out) : QW_OK;
}

void qrel_dispose(QrelFrame *out)
{
    free((void *)out->changes);
    *out=(QrelFrame){0};
}

/* For old inputs a,b and replacements x,y the difference is
 * (x-a)*b + x*(y-b). The second term includes simultaneous edits.
 * Use wide intermediates so withdrawals can cancel additions. */
static QwStatus join(const QiRelations *schema, const QiRule *rule, const int64_t *old,
                     int64_t *fresh, uint32_t t, QrelFrame *out)
{
    uint32_t n=schema->keys;
    bool counted=rule->mode==QREL_COUNT;
    int64_t *result=fresh+n*t;
    unsigned base=rule->input*n;
    __int128 *sum=counted ? calloc(n,sizeof *sum) : NULL;
    if (counted && !sum) return QW_ENOMEM;
    if (counted && old) for (uint32_t i=0; i<n; i++) sum[i]=old[n*t+i];
    for (uint32_t j=0; j<rule->length; j++) {
        QiMatch m=rule->terms[j];
        int64_t x=fresh[base+m.left], y=fresh[base+m.right];
        if (base) { x=!!x; y=!!y; }
        out->probes++;
        if (!counted) {
            if (x && y) result[m.result]=1;
            continue;
        }
        if (x && y>INT64_MAX/x) { free(sum); return QW_ETYPE; }
        int64_t a=old ? old[base+m.left] : 0, b=old ? old[base+m.right] : 0;
        if (base) { a=!!a; b=!!b; }
        if (a!=x || b!=y) sum[m.result]+=(__int128)(x-a)*b+(__int128)x*(y-b);
    }
    if (counted) for (uint32_t i=0; i<n; i++) {
        if (sum[i]<0 || sum[i]>INT64_MAX) { free(sum); return QW_ETYPE; }
        result[i]=(int64_t)sum[i];
    }
    free(sum);
    return QW_OK;
}

static QwStatus evaluate(const QrelStore *s, int64_t *fresh, bool reset, bool advance, QrelFrame *out)
{
    const int64_t *old=reset ? NULL : s->counts;
    const QiRelations *schema=s->schema;
    const unsigned n=schema->keys;
    if (advance && s->step==UINT64_MAX) return QW_ETIME;
    out->step=reset ? 0 : s->step+advance;
    for (uint32_t j=1; j<schema->tables; j++) {
        unsigned t=schema->order[j-1];
        const QiRule *rule=schema->rules+t-1;
        unsigned base=rule->input*n;
        if (rule->mode==QREL_NEXT) {
            if (!old) continue;
            if (!advance) { memcpy(fresh+n*t,old+n*t,n*sizeof *fresh); continue; }
            for (unsigned k=0; k<rule->length; k++) {
                QiMatch term=rule->terms[k];
                bool left=s->step ? !!old[t*n+term.left] :
                    term.left/schema->size==term.left%schema->size;
                if (left && old[base+term.right]) fresh[n*t+term.result]=1;
                out->probes++;
            }
            continue;
        }
        QwStatus st=rule->mode==QREL_CLOSURE ?
            qrel_closure(rule,n,old ? old+base : NULL,old ? old+n*t : NULL,fresh+base,fresh+n*t,out) :
            join(schema,rule,old,fresh,t,out);
        if (st) return st;
    }
    return changes(s->schema,fresh,old,out);
}

QwStatus qrel_sample(const QrelStore *s, const QoValue *old, const QoFrame *frame,
                     bool advance, QrelFrame *out)
{
    if (!s) return QW_OK;
    const QiRelations *schema=s->schema;
    int64_t *fresh=calloc(cells(schema),sizeof *fresh);
    if (!fresh) return QW_ENOMEM;
    for (uint32_t i=0; i<schema->nfacts; i++) {
        const QiFact *fact=schema->facts+i;
        QoValue v=frame->snapshot ? (QoValue){0} : old[fact->observation];
        for (uint32_t j=0; j<frame->count; j++)
            if (frame->changes[j].field==fact->observation) v=frame->changes[j].add;
        if (v.kind==QO_TRUTH && v.truth==QO_TRUE) fresh[fact->key]++;
    }
    QwStatus st=evaluate(s,fresh,frame->snapshot,advance,out);
    free(fresh);
    return st;
}

static bool entailed(uint64_t rows, unsigned field)
{
    if (!rows) return false;
    while (rows) {
        unsigned tuple=__builtin_ctzll(rows);
        if (!(tuple&(1u<<field))) return false;
        rows &= rows-1;
    }
    return true;
}

QwStatus qrel_project(const QrelStore *s, const QpRow *view, uint32_t count, unsigned fields,
                      bool advance, QrelFrame *out)
{
    if (!s) return QW_OK;
    const QiRelations *schema=s->schema;
    int64_t *fresh=calloc(cells(schema),sizeof *fresh);
    if (!fresh) return QW_ENOMEM;
    for (unsigned i=0; i<schema->nfacts; i++) {
        const QiFact *f=&schema->facts[i];
        if (f->field==QI_NONE || !(fields&(1u<<f->field))) continue;
        for (unsigned j=0; j<count; j++) if (entailed(view[j].tuples,f->field)) fresh[f->key]++;
    }
    QwStatus st=evaluate(s,fresh,false,advance,out);
    free(fresh);
    return st;
}

QwStatus qrel_revise(QrelStore *s, const QrelChange *edits, uint32_t n,
                     bool advance, const QrelFrame **out)
{
    if (!s || !out || (n && !edits)) return QW_ENAME;
    const QiRelations *schema=s->schema;
    int64_t *fresh=calloc(cells(schema),sizeof *fresh);
    __int128 *sum=calloc(schema->keys,sizeof *sum);
    if (!fresh || !sum) { free(fresh); free(sum); return QW_ENOMEM; }
    QwStatus st=QW_OK;
    for (uint32_t j=0; j<n; j++) {
        if (edits[j].table || edits[j].key>=schema->keys) { st=QW_ETYPE; break; }
        sum[edits[j].key]+=edits[j].delta;
    }
    for (uint32_t j=0; !st && j<schema->keys; j++) {
        sum[j]+=s->counts[j];
        if (sum[j]<0 || sum[j]>INT64_MAX) st=QW_ECONTRADICTION;
        else fresh[j]=(int64_t)sum[j];
    }
    QrelFrame result={0};
    if (!st) st=evaluate(s,fresh,false,advance,&result);
    if (!st) {
        qrel_dispose(&s->last);
        s->last=result;
        qrel_accept(s,&s->last,false);
        *out=&s->last;
    }
    free(fresh);
    free(sum);
    return st;
}

QrelStore *qrel_clone(const QrelStore *s)
{
    QrelStore *copy=qrel_new(s->schema);
    if (!copy) return NULL;
    memcpy(copy->counts,s->counts,cells(s->schema)*sizeof *s->counts);
    copy->step=s->step;
    return copy;
}

QwStatus qrel_difference(const QrelStore *s, const QrelStore *old, QrelFrame *out)
{
    if (!s || !old || s->schema!=old->schema) return QW_ETYPE;
    out->step=s->step;
    return changes(s->schema,s->counts,old->counts,out);
}
