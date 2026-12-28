#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#include "plan_test.h"
#include <time.h>

static uint64_t now(void)
{
    struct timespec t;
#ifdef CLOCK_MONOTONIC_RAW
    clock_gettime(CLOCK_MONOTONIC_RAW,&t);
#else
    clock_gettime(CLOCK_MONOTONIC,&t);
#endif
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}

static void index_trial(const QiRelations *schema, bool dense)
{
    const unsigned n=schema->size, cells=schema->keys;
    QrelStore *stores[3]={0};
    uint64_t probes[4]={0}, elapsed[4]={0};
    for (unsigned i=0; i<3; i++) {
        stores[i]=qrel_new(schema);
        CHECK(qrel_method(stores[i],(QrelMethod)i)==QW_OK);
    }
    int64_t *input=calloc(cells,sizeof *input);
    QrelChange *edits=calloc(cells,sizeof *edits);
    uint64_t seed=351;
    unsigned steps=128;
    for (unsigned t=0; t<steps; t++) {
        unsigned count=(!t || dense) ? cells : 2;
        for (unsigned i=0; i<count; i++) {
            unsigned key=count==cells ? i : (t*37+i*127)%cells;
            unsigned v=input[key] ? 0 : 1+t_rand(&seed)%4;
            edits[i]=(QrelChange){0,key,v-input[key]};
            input[key]=v;
        }
        const QrelFrame *frame[3];
        for (unsigned j=0; j<3; j++) {
            unsigned i=(t+j)%3;
            uint64_t begin=now();
            QwStatus st=qrel_revise(stores[i],edits,count,false,frame+i);
            elapsed[i]+=now()-begin;
            CHECK(!st);
            probes[i]+=frame[i]->probes;
        }
        CHECK(dense || !t || frame[0]->indexed);
        CHECK(!dense || frame[0]->scans);
        for (unsigned i=1; i<3; i++) {
            CHECK(frame[i]->count==frame[0]->count);
            for (unsigned j=0; j<frame[0]->count && j<frame[i]->count; j++) {
                const QrelChange *x=frame[0]->changes+j, *y=frame[i]->changes+j;
                CHECK(x->table==y->table && x->key==y->key && x->delta==y->delta);
            }
        }
        unsigned key=t*67%cells;
        int64_t point=-1, expected=0;
        uint64_t begin=now();
        QwStatus st=qrel_point(schema,1,key,input,&point,&probes[3]);
        elapsed[3]+=now()-begin;
        for (unsigned j=0; j<n; j++) expected+=input[(key/n)*n+j]*input[j*n+key%n];
        CHECK(!st && point==expected && qrel_support(stores[0],1,key)==expected);
    }
    CHECK(probes[3]==n*steps);
    if (dense) CHECK(probes[2]>probes[1]);
    else CHECK(probes[0]<probes[1]);
    if (getenv("QUAD_MEASURE_JOIN")) {
        const char *method[]={"auto","scan","index","point"};
        for (unsigned i=0; i<4; i++) printf("join %s %s probes=%llu us/step=%.3f\n",dense?"dense":"sparse",
            method[i],(unsigned long long)probes[i],elapsed[i]/(1000.*steps));
    }
    for (unsigned i=0; i<3; i++) qrel_free(stores[i]);
    free(input); free(edits);
}

void test_relation_index(void)
{
    char src[8192];
    unsigned size=32;
    unsigned n=(unsigned)snprintf(src,sizeof src,
        "#P:#Phenomenon & {bit:bool}\np:#P\nb:#Observe & {path:\"p.bit\"}\n"
        "join:#Rule & {body:#Follow,timing:\"once\",support:\"count\"}\n");
    for (unsigned i=0; i<size; i++)
        n+=(unsigned)snprintf(src+n,sizeof src-n,
            "f%u:#Fact & {field:\"b\",row:{source:\"x%u\",target:\"x%u\"}}\n",i,i,i);
    uint64_t begin=now();
    QIr *ir=t_program(src);
    uint64_t compile=now()-begin;
    if (!ir) return;
    const QiRelations *s=ir->relations;
    CHECK(s->tables==2 && s->rules[0].indexed && s->rules[0].length==size*size*size);
    if (getenv("QUAD_MEASURE_JOIN"))
        printf("join compile_us=%.3f bytes=%zu\n",compile/1000.,qrel_index_bytes(s));
    index_trial(s,false);
    index_trial(s,true);
    qi_free(ir);

    ir=t_program(
        "#P:#Phenomenon & {bit:bool}\np:#P\nb:#Observe & {path:\"p.bit\"}\n"
        "xy:#Fact & {field:\"b\",row:{source:\"x\",target:\"y\"}}\n"
        "xx:#Fact & {field:\"b\",row:{source:\"x\",target:\"x\"}}\n"
        "limited:#Rule & {body:#Follow & {left:{source:\"x\"}},timing:\"once\",support:\"presence\"}\n");
    if (!ir) return;
    s=ir->relations;
    CHECK(!s->rules[0].indexed);
    QrelStore *store=qrel_new(s);
    CHECK(!qrel_method(store,QREL_INDEX));
    const QrelFrame *f;
    QrelChange in={0,qrel_key(s,"x","x"),1};
    CHECK(!qrel_revise(store,&in,1,false,&f) && f->scans && !f->indexed);
    qrel_free(store);
    qi_free(ir);
}

/* Before and after the simultaneous replacement there is no path
 * from a to e. Mixing either half of one version with the other can
 * create three products of INT64_MAX by INT64_MAX. */
void test_relation_cancellation(void)
{
    QIr *ir=t_program(
        "#P:#Phenomenon & {bit:bool}\np:#P\nflag:#Observe & {path:\"p.bit\"}\n"
        "ab:#Fact & {field:\"flag\",row:{source:\"a\",target:\"b\"}}\n"
        "cd:#Fact & {field:\"flag\",row:{source:\"c\",target:\"d\"}}\n"
        "de:#Fact & {field:\"flag\",row:{source:\"d\",target:\"e\"}}\n"
        "join:#Rule & {body:#Follow,timing:\"once\",support:\"count\"}\n");
    if (!ir) return;
    const QiRelations *s=ir->relations;
    CHECK(s->size==5 && s->rules[0].indexed);
    const char *names[]={"b","c","d"};
    for (unsigned mode=QREL_AUTO; mode<=QREL_INDEX; mode++) {
        QrelStore *store=qrel_new(s);
        CHECK(!qrel_method(store,mode));
        const QrelFrame *f;
        QrelChange rows[6];
        for (unsigned i=0; i<3; i++) rows[i]=(QrelChange){0,qrel_key(s,names[i],"e"),INT64_MAX};
        CHECK(!qrel_revise(store,rows,3,false,&f) && f->count==3);
        for (unsigned i=0; i<3; i++) {
            rows[i].delta=-INT64_MAX;
            rows[i+3]=(QrelChange){0,qrel_key(s,"a",names[i]),INT64_MAX};
        }
        CHECK(!qrel_revise(store,rows,6,false,&f) && f->count==6);
        CHECK(qrel_support(store,1,qrel_key(s,"a","e"))==0);
        QrelChange too_many={0,qrel_key(s,"b","e"),2};
        CHECK(qrel_revise(store,&too_many,1,false,&f)==QW_ETYPE);
        CHECK(qrel_support(store,0,too_many.key)==0 && qrel_support(store,1,qrel_key(s,"a","e"))==0);
        too_many.delta=1;
        CHECK(!qrel_revise(store,&too_many,1,false,&f));
        CHECK(qrel_support(store,1,qrel_key(s,"a","e"))==INT64_MAX);
        qrel_free(store);
    }
    qi_free(ir);
}
