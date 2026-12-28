#include "observe/facts.h"
#include "observe/monitor.h"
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
    if (!n) { result->count=0; result->changes=NULL; return QW_OK; }
    QrelChange *out=malloc(n*sizeof *out);
    if (!out) return QW_ENOMEM;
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

QwStatus qrel_method(QrelStore *s, QrelMethod method)
{
    if (!s || (unsigned)method>QREL_INDEX) return QW_ETYPE;
    s->method=method;
    return QW_OK;
}

size_t qrel_index_bytes(const QiRelations *s)
{
    size_t total=0;
    if (s) for (unsigned i=1; i<s->tables; i++)
        total+=3*(s->keys+1+s->rules[i-1].length)*sizeof(uint32_t);
    return total;
}

static int64_t operand(const QiRule *r, const int64_t *v, unsigned key)
{
    return r->input ? !!v[key] : v[key];
}

static QwStatus point(const QiRule *r, uint32_t key, const int64_t *in, int64_t *out, uint64_t *probes)
{
    unsigned start=r->indexed ? r->result.begin[key] : 0;
    unsigned stop=r->indexed ? r->result.begin[key+1] : r->length;
    __int128 count=0;
    for (unsigned i=start; i<stop; i++) {
        QiMatch t=r->terms[r->indexed ? r->result.terms[i] : i];
        if (probes) (*probes)++;
        if (t.result!=key) continue;
        int64_t a=operand(r,in,t.left), b=operand(r,in,t.right);
        if (r->mode==QREL_PRESENT) {
            if (a && b) { count=1; break; }
        } else {
            count+=(__int128)a*b;
            if (count>INT64_MAX) return QW_ETYPE;
        }
    }
    *out=(int64_t)count;
    return QW_OK;
}

QwStatus qrel_point(const QiRelations *s, uint32_t table, uint32_t key, const int64_t *in,
                    int64_t *out, uint64_t *probes)
{
    if (!s || !in || !out || table==0 || table>=s->tables || key>=s->keys) return QW_ENAME;
    const QiRule *r=&s->rules[table-1];
    if (r->mode!=QREL_COUNT && r->mode!=QREL_PRESENT) return QW_EINAPPLICABLE;
    for (unsigned i=0; i<s->keys; i++) if (in[i]<0) return QW_ECONTRADICTION;
    return point(r,key,in,out,probes);
}

static QwStatus scan(const QiRule *r, const int64_t *in, int64_t *result, QrelFrame *out)
{
    out->scans++;
    for (unsigned j=0; j<r->length; j++) {
        QiMatch t=r->terms[j];
        int64_t x=operand(r,in,t.left), y=operand(r,in,t.right);
        out->probes++;
        if (!x || !y) continue;
        if (r->mode==QREL_PRESENT) result[t.result]=1;
        else {
            if (y>(INT64_MAX-result[t.result])/x) return QW_ETYPE;
            result[t.result]+=x*y;
        }
    }
    return QW_OK;
}

/* Visit each affected pair once. When both operands changed, the
 * left index owns the pair. The two actual products must fit the
 * count range. A cross-version product has no such bound. */
static QwStatus join(const QrelStore *s, const QiRule *r, const int64_t *old,
                     int64_t *fresh, uint32_t t, QrelFrame *out)
{
    uint32_t n=s->schema->keys;
    int64_t *result=fresh+n*t;
    const int64_t *after=fresh+n*r->input;
    if (!old || !r->indexed || s->method==QREL_SCAN) return scan(r,after,result,out);
    const int64_t *before=old+n*r->input;
    unsigned affected=0;
    for (unsigned i=0; i<n; i++)
        if (operand(r,before,i)!=operand(r,after,i))
            affected+=r->left.begin[i+1]-r->left.begin[i]+r->right.begin[i+1]-r->right.begin[i];
    if (s->method==QREL_AUTO && affected*3>=r->length) return scan(r,after,result,out);
    out->indexed++;
    memcpy(result,old+n*t,n*sizeof *result);
    if (!affected) return QW_OK;
    __int128 *delta=calloc(n,sizeof *delta);
    if (!delta) return QW_ENOMEM;
    for (unsigned i=0; i<n; i++) {
        if (operand(r,before,i)==operand(r,after,i)) continue;
        for (unsigned axis=0; axis<2; axis++) {
            QiMatchIndex index=axis ? r->right : r->left;
            for (unsigned k=index.begin[i]; k<index.begin[i+1]; k++) {
                QiMatch m=r->terms[index.terms[k]];
                out->probes++;
                if (r->mode==QREL_PRESENT) { delta[m.result]=1; continue; }
                int64_t x=operand(r,after,m.left), y=operand(r,after,m.right);
                int64_t a=operand(r,before,m.left), b=operand(r,before,m.right);
                if (axis && x!=a) continue;
                if ((x && y>INT64_MAX/x) || (a && b>INT64_MAX/a)) { free(delta); return QW_ETYPE; }
                delta[m.result]+=(__int128)x*y-(__int128)a*b;
            }
        }
    }
    QwStatus st=QW_OK;
    for (unsigned i=0; i<n && !st; i++) if (delta[i]) {
        if (r->mode==QREL_PRESENT) st=point(r,i,after,result+i,&out->probes);
        else {
            __int128 value=result[i]+delta[i];
            if (value<0 || value>INT64_MAX) st=QW_ETYPE;
            else result[i]=(int64_t)value;
        }
    }
    free(delta);
    return st;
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
            join(s,rule,old,fresh,t,out);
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
    copy->method=s->method;
    copy->step=s->step;
    return copy;
}

QwStatus qrel_difference(const QrelStore *s, const QrelStore *old, QrelFrame *out)
{
    if (!s || !old || s->schema!=old->schema) return QW_ETYPE;
    out->step=s->step;
    return changes(s->schema,s->counts,old->counts,out);
}

typedef struct {
    const QpMonitor *m;
    const QpFrame *frame;
    const QpRow *after;
    uint32_t count;
    int64_t *partials;
} Contributions;

static uint32_t first_lane(const QpRow *rows, uint32_t count, uint32_t lane)
{
    uint32_t lo=0;
    while (lo<count) {
        uint32_t mid=lo+(count-lo)/2;
        if (rows[mid].lane<lane) lo=mid+1;
        else count=mid;
    }
    return lo;
}

static uint64_t at(const QpRow *rows, uint32_t n, uint32_t *pos, uint32_t lane)
{
    while (*pos<n && rows[*pos].lane<lane) (*pos)++;
    return *pos<n && rows[*pos].lane==lane ? rows[*pos].tuples : 0;
}

/* A partial tuple removal can turn an unknown field into a fact.
 * Compare entailment on both entire rows at each changed lane. */
static QwStatus contribute(void *ctx, unsigned rank, unsigned begin, unsigned end, QpFrame *cost)
{
    const Contributions *c=ctx;
    const QpFrame *f=c->frame;
    const QpMonitor *m=c->m;
    const QiRelations *s=m->relations->schema;
    int64_t *part=c->partials+(size_t)rank*s->nfacts;
    unsigned first=f->changes[begin].lane;
    unsigned a=first_lane(m->view,m->count,first), b=first_lane(c->after,c->count,first);
    for (unsigned i=begin; i<end; i++) {
        const QpDelta *d=f->changes+i;
        uint64_t before=at(m->view,m->count,&a,d->lane);
        uint64_t after=at(c->after,c->count,&b,d->lane);
        for (unsigned j=0; j<s->nfacts; j++) {
            const QiFact *fact=s->facts+j;
            if (fact->field==QI_NONE) continue;
            unsigned mask=1u<<fact->field;
            bool old=(f->old_fields&mask) && entailed(before,fact->field);
            bool now=(f->fields&mask) && entailed(after,fact->field);
            if (old!=now) {
                part[j]+=(int)now-(int)old;
                cost->contributions++;
            }
        }
    }
    return QW_OK;
}

/* Each program fact contributes at most one support per lane. Sum all
 * partitions before running one copy of each global or delayed rule. */
QwStatus qrel_parallel(const QpMonitor *m, const QpRow *rows, uint32_t count, bool advance, QpFrame *f)
{
    const QrelStore *store=m->relations;
    const QiRelations *s=store->schema;
    unsigned n=f->count<qp_workers(m) ? f->count : qp_workers(m);
    f->partial_bytes=(size_t)s->nfacts*n*sizeof(int64_t);
    int64_t *part=n ? calloc(1,f->partial_bytes) : NULL;
    if (n && !part) return QW_ENOMEM;
    Contributions c={m,f,rows,count,part};
    QwStatus st=qp_parallel(m,f->count,1,contribute,&c,f);
    if (st) { free(part); return st; }
    uint64_t start=m->opt.measure ? qp_now_ns() : 0;
    int64_t *fresh=calloc(cells(s),sizeof *fresh);
    if (!fresh) { free(part); return QW_ENOMEM; }
    memcpy(fresh,store->counts,s->keys*sizeof *fresh);
    /* At most 2^20 lanes times fewer than 2^32 declarations. */
    for (unsigned i=0; i<n; i++) for (unsigned j=0; j<s->nfacts; j++)
        fresh[s->facts[j].key]+=part[(size_t)i*s->nfacts+j];
    free(part);
    for (unsigned i=0; i<s->keys; i++) if (fresh[i]<0) { st=QW_ECONTRADICTION; break; }
    if (!st) st=evaluate(store,fresh,false,advance,&f->relations);
    free(fresh);
    if (start) f->rules_ns=qp_now_ns()-start;
    return st;
}
