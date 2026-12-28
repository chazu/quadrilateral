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

static unsigned reach3(unsigned edges)
{
    for (unsigned k=0; k<3; k++)
        for (unsigned i=0; i<3; i++)
            for (unsigned j=0; j<3; j++)
                if ((edges&(1u<<(3*i+k))) && (edges&(1u<<(3*k+j)))) edges|=1u<<(3*i+j);
    return edges;
}

static bool replace3(QrelStore *store, unsigned old, unsigned next, unsigned table, unsigned truth,
                     const QrelFrame **frame)
{
    QrelChange edits[9];
    unsigned n=0;
    for (unsigned i=0; i<9; i++) {
        int64_t a=(old>>i)&1, b=(next>>i)&1;
        if (a!=b) edits[n++]=(QrelChange){0,i,b-a};
    }
    if (qrel_revise(store,edits,n,false,frame)!=QW_OK) return false;
    for (unsigned i=0; i<9; i++)
        if (qrel_support(store,table,i)!=((truth>>i)&1)) return false;
    return true;
}

void test_relations_closure(void)
{
    QIr *ir=t_fixture("tests/data/observe/counts.quad");
    if (!ir) return;
    const QiRelations *s=ir->relations;
    unsigned table=qrel_find(s,"reach");
    CHECK(table!=QI_NONE);
    QrelStore *store=qrel_new(s);
    const QrelFrame *f;
    unsigned truth[512];
    for (unsigned n=0; n<512; n++) truth[n]=reach3(n);
    unsigned last=0, tested=0;
    for (unsigned old=0; old<512; old++) for (unsigned next=0; next<512; next++) {
        CHECK(replace3(store,last,old,table,truth[old],&f));
        CHECK(replace3(store,old,next,table,truth[next],&f));
        unsigned result=truth[old];
        for (unsigned i=0; i<f->count; i++) if (f->changes[i].table==table) {
            unsigned bit=1u<<f->changes[i].key;
            if (f->changes[i].delta==1) result|=bit;
            else if (f->changes[i].delta==-1) result&=~bit;
            else CHECK(false);
        }
        CHECK(result==truth[next]);
        last=next;
        tested++;
    }
    CHECK(tested==262144);
    /* b and c have unrelated loops. Removing a->b must leave both
     * loops alone and cannot let b->b justify its own incoming edge. */
    unsigned loops=(1u<<4)|(1u<<8);
    CHECK(replace3(store,last,loops|2,table,loops|2,&f));
    CHECK(replace3(store,loops|2,loops,table,loops,&f));
    CHECK(f->invalidated==1 && f->rederived==0 && f->probes);
    CHECK(replace3(store,loops,loops,table,loops,&f));
    CHECK(f->invalidated==0 && f->rederived==0 && !f->count);
    qrel_free(store);
    qi_free(ir);
}

static unsigned compose3(unsigned left, unsigned right)
{
    unsigned result=0;
    for (unsigned i=0; i<3; i++) for (unsigned j=0; j<3; j++) for (unsigned k=0; k<3; k++)
        if ((left&(1u<<(i*3+j))) && (right&(1u<<(j*3+k)))) result|=1u<<(i*3+k);
    return result;
}

static unsigned present3(QrelStore *s, unsigned t)
{
    unsigned result=0;
    for (unsigned i=0; i<9; i++) if (qrel_support(s,t,i)) result|=1u<<i;
    return result;
}

void test_relations_time(void)
{
    QIr *ir=t_fixture("tests/data/observe/counts.quad");
    if (!ir) return;
    const QiRelations *s=ir->relations;
    unsigned reach=qrel_find(s,"reach"), next=qrel_find(s,"advance"), chain=qrel_find(s,"chain");
    CHECK(next!=QI_NONE && chain!=QI_NONE);
    unsigned different=0;
    const QrelFrame *f;
    for (unsigned i=0; i<512; i++) {
        QrelStore *store=qrel_new(s);
        unsigned base=i, output=0;
        CHECK(replace3(store,0,i,reach,reach3(i),&f));
        CHECK(present3(store,next)==0);
        for (unsigned t=1; t<=8; t++) {
            CHECK(!qrel_revise(store,NULL,0,true,&f));
            output=compose3(t==1 ? 273 : output,base);
            CHECK(f->step==t && present3(store,next)==output);
            if (t==1) different+=output!=reach3(base);
            for (unsigned j=0; j<2; j++) {
                unsigned replacement=(i*17+t*11+j*137)%512;
                unsigned live=reach3(replacement);
                CHECK(replace3(store,base,replacement,reach,live,&f));
                CHECK(f->step==t && present3(store,next)==output);
                CHECK(present3(store,chain)==compose3(live,live));
                base=replacement;
            }
        }
        qrel_free(store);
    }
    CHECK(different==341);
    QpMonitor *m=qp_open(ir,1);
    QpReplica *v=qp_replica(ir->relation,1);
    const QpFrame *a;
    CHECK(!qp_select(m,&(QpSelection){.all=true,.fields=3},&a) && !qp_apply(v,a));
    CHECK(!qp_advance(m,&(QpInput){.time=1,.base.command={0,3}},&a) && !qp_apply(v,a));
    CHECK(qp_support(v,next,qrel_key(s,"a","b"))==1);
    QpCheckpoint *saved;
    CHECK(!qp_checkpoint(m,&saved));
    CHECK(!qp_advance(m,&(QpInput){.time=2,.base.command={3,3}},&a) && !qp_apply(v,a));
    CHECK(!qp_support(v,next,qrel_key(s,"a","b")));
    CHECK(!qp_restore(&m,saved,&a) && !qp_apply(v,a));
    CHECK(qp_support(v,next,qrel_key(s,"a","b"))==1);
    CHECK(!qp_advance(m,&(QpInput){.time=2,.base.command={3,3}},&a) && !qp_apply(v,a));
    CHECK(!qp_support(v,next,qrel_key(s,"a","b")));
    qp_forget(saved); qp_release(v); qp_close(m); qi_free(ir);
}

void test_relation_feedback(void)
{
    QIr *ir=t_fixture("tests/data/observe/feedback-rule.quad");
    if (!ir) return;
    QWorld *w=NULL;
    CHECK(!qi_instantiate(ir,1,NULL,&w,NULL));
    QoStream *stream=qo_subscribe(ir,1,2);
    QoReplica *reader=qo_replica(ir,1);
    const QoFrame *frame;
    qn_set_budget(qw_net(w),1);
    CHECK(qw_run(w,0)==QW_EINAPPLICABLE);
    CHECK(qo_sample(stream,w,NULL,&frame)==QW_EINAPPLICABLE && !qo_revision(reader));
    qn_set_budget(qw_net(w),0);
    CHECK(!qw_run(w,0));
    unsigned table=qrel_find(ir->relations,"paths"), key=qrel_key(ir->relations,"a","d");
    QWorld *fresh=NULL;
    for (unsigned t=1; t<=50; t++) {
        uint64_t seed=1+(t%2);
        CHECK(!qw_input_set(w,"p.seed",seed));
        CHECK(!qo_sample(stream,w,NULL,&frame) && !qo_apply(reader,frame));
        CHECK(qw_get_set(w,"p.final")==((t%2) ? 2u:3u));
        CHECK(qo_support(reader,table,key)==(int)(t%2));
        CHECK(!qi_instantiate(ir,1,NULL,&fresh,NULL));
        CHECK(!qw_input_set(fresh,"p.seed",seed) && !qw_run(fresh,0));
        for (uint32_t i=0; i<ir->ncells; i++)
            CHECK(qn_get_set(qw_network(fresh),i)==qn_get_set(qw_network(w),i));
        qw_free(fresh);
    }
    qo_unsubscribe(stream); qo_release(reader);
    qi_free(ir);
    CHECK(!qw_input_set(w,"p.seed",2) && qw_get_set(w,"p.final")==2);
    qw_free(w);
}
