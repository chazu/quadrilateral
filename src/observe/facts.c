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
    if (s) { free(s->counts); free(s); }
}

size_t qrel_bytes(const QrelStore *s)
{
    return s ? sizeof *s+cells(s->schema)*sizeof *s->counts : 0;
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
    return s ? changes(s->schema,s->counts,NULL,out) : QW_OK;
}

void qrel_dispose(QrelFrame *out)
{
    free((void *)out->changes);
    *out=(QrelFrame){0};
}

QwStatus qrel_sample(const QrelStore *s, const QoValue *old, const QoFrame *frame,
                     bool advance, QrelFrame *out)
{
    (void)advance;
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
    for (unsigned j=1; j<schema->tables; j++) {
        const QiRule *rule=&schema->rules[j-1];
        for (unsigned k=0; k<rule->length; k++) {
            QiMatch term=rule->terms[k];
            if (fresh[term.left] && fresh[term.right]) fresh[j*schema->keys+term.result]=1;
            out->probes++;
        }
    }
    QwStatus st=changes(schema,fresh,frame->snapshot ? NULL : s->counts,out);
    free(fresh);
    return st;
}
