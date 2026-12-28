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
