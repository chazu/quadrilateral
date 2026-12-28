#include "plan_test.h"

void test_relations_facts(void)
{
    QIr *ir=t_fixture("tests/data/observe/facts.quad");
    if (!ir) return;
    const QiRelations *s=ir->relations;
    CHECK(s && s->size==3 && s->nfacts==3);
    if (!s) { qi_free(ir); return; }
    uint32_t key=qrel_key(s,"north","center");
    CHECK(s->facts[0].key==key && s->facts[1].key==key && qrel_key(s,"missing","center")==QI_NONE);
    QWorld *w=NULL;
    CHECK(!qi_instantiate(ir,1,NULL,&w,NULL) && !qw_run(w,0));
    QoStream *stream=qo_subscribe(ir,4,2);
    QoReplica *r=qo_replica(ir,4), *lag=qo_replica(ir,4);
    const QoFrame *f;
    CHECK(!qo_sample(stream,w,NULL,&f) && !qo_apply(r,f));
    CHECK(!f->relations.count && !qo_support(r,QREL_BASE,key));
    CHECK(!qw_input_set(w,"unit.x",2) && !qw_input_set(w,"unit.y",2));
    CHECK(!qo_sample(stream,w,NULL,&f) && !qo_apply(r,f));
    CHECK(f->relations.count==1 && f->relations.changes[0].delta==2);
    CHECK(qo_support(r,QREL_BASE,key)==2);
    bool want[]={false,true,false};
    CHECK(!qo_sample(stream,w,want,&f) && !qo_apply(r,f));
    CHECK(f->relations.count==1 && f->relations.changes[0].delta==-1);
    CHECK(!qo_follow(stream,lag,&f) && f->snapshot && !qo_apply(lag,f) && qo_support(lag,QREL_BASE,key)==1);
    CHECK(!qw_input_set(w,"unit.y",3));
    CHECK(!qo_sample(stream,w,want,&f) && !qo_apply(r,f));
    CHECK(!qo_support(r,QREL_BASE,key) && qo_at(r,1)->truth==QO_UNKNOWN);
    qo_unsubscribe(stream);
    qo_release(r); qo_release(lag); qw_free(w); qi_free(ir);
}

void test_relations_join(void)
{
    QIr *ir=t_fixture("tests/data/observe/joins.quad");
    if (!ir) return;
    const QiRelations *s=ir->relations;
    CHECK(s && s->size==4 && s->tables==4);
    if (!s) { qi_free(ir); return; }
    uint32_t paths=qrel_find(s,"paths"), peers=qrel_find(s,"peers"), rejected=qrel_find(s,"reject");
    CHECK(paths==1 && peers==2 && rejected==3 && s->rules[2].length==0);
    QWorld *w=NULL;
    CHECK(!qi_instantiate(ir,1,NULL,&w,NULL));
    QoStream *stream=qo_subscribe(ir,91,2);
    QoReplica *copy=qo_replica(ir,91);
    const char *names[]={"input.x","input.y","input.z"};
    const QoFrame *f;
    for (unsigned v=0; v<8; v++) {
        for (unsigned i=0; i<3; i++) CHECK(!qw_input_set(w,names[i],1+((v>>i)&1)));
        CHECK(!qo_sample(stream,w,NULL,&f) && !qo_apply(copy,f));
        for (uint32_t k=0; k<s->keys; k++) {
            bool joined=false, common=false;
            for (uint32_t i=0; i<3; i++) for (uint32_t j=0; j<3; j++) {
                if (!(v&(1u<<i)) || !(v&(1u<<j))) continue;
                unsigned x=s->facts[i].key, y=s->facts[j].key;
                if (x/s->size!=k/s->size) continue;
                joined |= x%s->size==y/s->size && y%s->size==k%s->size;
                common |= x%s->size==y%s->size && y/s->size==k%s->size;
            }
            CHECK(qo_support(copy,paths,k)==joined);
            CHECK(qo_support(copy,peers,k)==common);
            CHECK(!qo_support(copy,rejected,k));
        }
    }
    qo_release(copy);
    qo_unsubscribe(stream);
    qw_free(w);
    qi_free(ir);
}

static void support_pair(unsigned index, unsigned count, QrelChange *row)
{
    *row=(QrelChange){0,index,count};
}

void test_relations_signed(void)
{
    QIr *ir=t_fixture("tests/data/observe/counts.quad");
    if (!ir) return;
    const QiRelations *s=ir->relations;
    QrelStore *store=qrel_new(s);
    const QrelFrame *f=NULL;
    uint32_t paths=qrel_find(s,"paths"), pairs=qrel_find(s,"pairs");
    int64_t prior[9]={0};
    for (unsigned pattern=0; pattern<19683; pattern++) {
        unsigned word=pattern;
        QrelChange edits[9];
        for (unsigned i=0; i<9; i++) {
            unsigned n=word%3;
            support_pair(i,n,edits+i);
            edits[i].delta-=prior[i];
            prior[i]=n;
            word/=3;
        }
        CHECK(!qrel_revise(store,edits,9,false,&f));
        for (unsigned i=0; i<3; i++) for (unsigned k=0; k<3; k++) {
            int64_t expected=0;
            for (unsigned j=0; j<3; j++) expected+=prior[3*i+j]*prior[3*j+k];
            CHECK(qrel_support(store,paths,3*i+k)==expected);
            CHECK(qrel_support(store,pairs,3*i+k)==!!expected);
        }
    }
    QrelChange cancel[]={{0,1,-20},{0,1,20}};
    CHECK(!qrel_revise(store,cancel,2,false,&f) && f->count==0);
    CHECK(qrel_revise(store,cancel,1,false,&f)==QW_ECONTRADICTION && qrel_support(store,0,1)==2);
    QrelChange huge={0,0,INT64_MAX-2};
    CHECK(qrel_revise(store,&huge,1,false,&f)==QW_ETYPE);
    CHECK(qrel_support(store,0,0)==2 && qrel_support(store,paths,0)==12);
    qrel_free(store);
    QpMonitor *m=qp_open(ir,23);
    QpReplica *reader=qp_replica(ir->relation,23);
    const QpFrame *view;
    CHECK(!qp_select(m,&(QpSelection){.fields=3,.all=true},&view) && !qp_apply(reader,view));
    unsigned ac=qrel_key(s,"a","c");
    CHECK(qp_support(reader,paths,ac)==17161 && qp_support(reader,pairs,ac)==1);
    QpOverride exceptions[]={{0,{{3,3},{0,0}}},{130,{{1,3},{0,0}}}};
    QpInput input={.time=1,.base.command={0,3},.count=2,.overrides=exceptions};
    CHECK(!qp_advance(m,&input,&view) && !qp_apply(reader,view));
    CHECK(qp_support(reader,paths,ac)==2 && qp_support(reader,pairs,ac)==1);
    input.time=2;
    input.count=1;
    CHECK(!qp_advance(m,&input,&view) && !qp_apply(reader,view));
    CHECK(qp_support(reader,paths,ac)==1 && qp_support(reader,pairs,ac)==1);
    input.time=3;
    input.count=0;
    CHECK(!qp_advance(m,&input,&view) && !qp_apply(reader,view));
    CHECK(!qp_support(reader,paths,ac) && !qp_support(reader,pairs,ac));
    qp_close(m); qp_release(reader);
    qi_free(ir);
}
