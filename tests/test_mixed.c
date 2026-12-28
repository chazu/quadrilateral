#include "plan_test.h"
#include "quad/word.h"

static void read_frame(const QIr *ir, const QxFrame *f, QoReplica *replica)
{
    const QoFrame *o=f->observations;
    CHECK(o && o->revision==f->revision && o->time==(int64_t)f->step);
    CHECK(!qo_apply(replica,o));
    for (unsigned i=0; i<ir->nobservations; i++)
        CHECK(qo_equal(*qo_at(replica,i),f->values[i]));
}

static void compare(const QIr *ir, const QxFrame *a, const QxFrame *b)
{
    CHECK(a->revision==b->revision && a->step==b->step && a->watch==b->watch);
    CHECK(a->tuples==b->tuples && a->added==b->added && a->removed==b->removed);
    CHECK(a->target==b->target && a->states==b->states && a->value==b->value);
    if (a->watch==QX_ALL) CHECK(!memcmp(a->all,b->all,ir->word->sites*sizeof *a->all));
    const QoFrame *x=a->observations, *y=b->observations;
    CHECK(x->count==y->count && x->relations.count==y->relations.count);
    for (unsigned i=0; i<x->count; i++) {
        CHECK(x->changes[i].field==y->changes[i].field);
        CHECK(qo_equal(x->changes[i].remove,y->changes[i].remove));
        CHECK(qo_equal(x->changes[i].add,y->changes[i].add));
    }
    for (unsigned i=0; i<x->relations.count; i++) {
        const QrelChange *r=x->relations.changes+i, *s=y->relations.changes+i;
        CHECK(r->table==s->table && r->key==s->key && r->delta==s->delta);
    }
}

void test_mixed_operations(void)
{
    QIr *ir=t_fixture("tests/data/observe/mixed.quad");
    if (!ir) return;
    CHECK(ir->bridge && ir->bridge->owned==3 && ir->bridge->count==2);
    QxSession *s[4]={0};
    QoReplica *replica[4]={0};
    for (unsigned i=0; i<4; i++) {
        CHECK(!qx_open(ir,&(QpOptions){.policy=i},true,s+i));
        CHECK((replica[i]=qo_replica(ir,1))!=NULL);
    }
    unsigned low=qo_find(ir,"low"), high=qo_find(ir,"high"), tick=0;
    unsigned whole=qo_find(ir,"whole");
    uint32_t words[32], sum=0;
    for (unsigned i=0; i<32; i++) words[i]=UINT32_MAX+i;
    unsigned bit=1, last=0;
    for (int lo=-3; lo<=7; lo++) for (int hi=lo; hi<=7; hi++) {
        QxInput input={"meter.x","%span",{lo,hi}};
        unsigned expected=0;
        for (int k=lo; k<=hi; k++) expected|=1u<<((k>=2)+2*(k>=4));
        CHECK(!(expected&4));
        QxPacket packet={tick%2,bit^(tick%2)};
        QxRequest q={.advance=true,.drive={tick,37*tick},.inputs=&input,.count=1,.affine=&packet,
                     .watch=tick%4==0 ? QX_ALL : tick%4==1 ? QX_TOTAL : QX_POINT,.site=tick%32};
        sum=0;
        for (unsigned i=0; i<32; i++) {
            words[i]=16*words[i]+tick*(i+1)+37*tick;
            sum+=words[i];
        }
        bit=packet.reading;
        tick++;
        const QxFrame *f[4]={0};
        for (unsigned i=0; i<4; i++) {
            CHECK(!qx_request(s[i],&q,&f[i]));
            if (!f[i]) break;
            read_frame(ir,f[i],replica[i]);
            if (i) compare(ir,f[0],f[i]);
            CHECK(qw_hash(qx_world(s[i]))==qw_hash(qx_world(s[0])));
            CHECK(f[i]->revision==tick && f[i]->step==tick && qw_now(qx_world(s[i]))==tick);
            CHECK(f[i]->states==expected && f[i]->tuples==expected);
            CHECK(f[i]->added==(expected&~last) && f[i]->removed==(last&~expected));
            CHECK(f[i]->target==bit && f[i]->belief->point==bit && !f[i]->belief->diff.n);
            const QoValue *view=f[i]->values;
            CHECK(view[low].truth==(lo>=2 ? QO_TRUE : hi<2 ? QO_FALSE : QO_UNKNOWN));
            CHECK(view[high].truth==(lo>=4 ? QO_TRUE : hi<4 ? QO_FALSE : QO_UNKNOWN));
            CHECK(view[whole].quanta.lo==(lo-(lo<0))/2 && view[whole].quanta.hi==(hi+(hi>0))/2);
            if (q.watch==QX_ALL) CHECK(!memcmp(words,f[i]->all,sizeof words));
            else CHECK(f[i]->value==(q.watch==QX_TOTAL ? sum : words[q.site]));
            QxSample sample;
            CHECK(!qx_sample(s[i],tick,&sample) && sample.step==tick && sample.commands==expected);
            CHECK(sample.affine.reading==bit && sample.drive.a==tick-1);
            if (tick>=5) CHECK(qx_sample(s[i],tick-4,&sample)==QW_ETIME);
        }
        last=expected;
    }
    for (unsigned i=0; i<4; i++) { qx_close(s[i]); qo_release(replica[i]); }
    qi_free(ir);
}

void test_mixed_atomic(void)
{
    QIr *ir=t_fixture("tests/data/observe/mixed.quad");
    if (!ir) return;
    QxSession *s=NULL;
    CHECK(!qx_open(ir,&(QpOptions){.policy=QP_AUTO},true,&s));
    const QxFrame *f=NULL;
    QxInput input={"meter.x","%span",{0,7}};
    QxPacket e={0,1};
    QxRequest q={.advance=true,.watch=QX_ALL,.count=1,.inputs=&input,.affine=&e};
    CHECK(!qx_request(s,&q,&f) && f->tuples==11 && f->target==1);
    uint64_t h=qw_hash(qx_world(s));
    const QWorld *before=qx_world(s);
    uint32_t prior=f->all[0];
    input.value=(QInterval){0,1};
    e.reading=0;
    CHECK(qx_request(s,&q,&f)==QW_ECONTRADICTION);
    e.reading=1;
    q.watch=QX_POINT;
    q.site=32;
    CHECK(qx_request(s,&q,&f)==QW_ETYPE);
    q.site=0;
    q.finite.command=(QpBits){1,1};
    CHECK(qx_request(s,&q,&f)==QW_EOWNER);
    q.finite.command=(QpBits){0};
    input.kind="%time";
    CHECK(qx_request(s,&q,&f)==QW_ETYPE);
    input.kind="%span";
    input.path="meter.half";
    CHECK(qx_request(s,&q,&f)!=QW_OK);
    CHECK(qx_world(s)==before && qw_hash(before)==h && qw_now(before)==1);
    CHECK(f->revision==1 && f->tuples==11 && f->all[0]==prior);
    QxSample sample;
    CHECK(qx_sample(s,2,&sample)==QW_ETIME);
    input.path="meter.x";
    CHECK(!qx_request(s,&q,&f) && f->revision==2 && f->tuples==1 && f->value==16*prior);
    qx_close(s);
    qi_free(ir);
}
