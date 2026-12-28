#include "plan_test.h"

typedef struct { int first, last; bool hit, missed; } Walks;

static void extend(Walks *s, int x, int t, int end, QInterval goal, int level, int first)
{
    if (first<0 && x>=level) first=t;
    if (t<end) {
        for (int step=-1; step<=1; step++) extend(s,x+step,t+1,end,goal,level,first);
    } else if (x>=goal.lo && x<=goal.hi) {
        if (first<0) s->missed=true;
        else {
            if (!s->hit || first<s->first) s->first=first;
            if (!s->hit || first>s->last) s->last=first;
            s->hit=true;
        }
    }
}

void test_interval_questions(void)
{
    unsigned totals[4]={0};
    for (int a=-2; a<=2; a++) for (int b=a; b<=2; b++)
        for (int l=-2; l<=2; l++) for (int h=l; h<=2; h++)
            for (int end=0; end<=6; end++) for (int k=-3; k<=3; k++) {
                Walks s={0};
                for (int x=a; x<=b; x++) extend(&s,x,0,end,(QInterval){l,h},k,-1);
                QtVerdict expected=s.hit ? (s.missed ? QT_POSSIBLE : QT_FORCED) :
                                           (s.missed ? QT_EXCLUDED : QT_INCONSISTENT);
                QtWindow result;
                CHECK(!qt_window((QInterval){a,b},end,(QInterval){l,h},k,&result));
                CHECK(expected==result.verdict);
                CHECK(!s.hit || (result.earliest==s.first && result.latest==s.last));
                totals[expected]++;
            }
    CHECK(totals[0]==784 && totals[1]==1686 && totals[2]==2787 && totals[3]==5768);
    QIr *ir=t_fixture("tests/data/observe/clock.quad");
    if (!ir) return;
    QWorld *w=NULL;
    CHECK(!qi_instantiate(ir,1,NULL,&w,NULL) && !qw_run(w,0));
    QtPermit ticket;
    CHECK(!qt_predict(w,0,20,&(QInterval){0,0},&ticket) && ticket.safe==9 && !qw_now(w));
    QtEvent e;
    CHECK(!qt_event(w,qo_find(ir,"warning"),&e));
    CHECK(e.tentative && e.hit.verdict==QT_POSSIBLE && e.hit.earliest==10 && e.hit.latest==10);
    CHECK(!qt_predict(w,0,10,&(QInterval){10,10},&ticket));
    CHECK(!qt_event(w,qo_find(ir,"warning"),&e) && e.hit.verdict==QT_FORCED);
    CHECK(!qt_predict(w,0,1,&(QInterval){9,9},&ticket) && ticket.safe==0);
    CHECK(!qt_event(w,qo_find(ir,"warning"),&e) && e.hit.verdict==QT_INCONSISTENT);
    qw_free(w); qi_free(ir);
}

void test_interval_invalidation(void)
{
    QIr *ir=t_fixture("tests/data/observe/clock.quad");
    if (!ir) return;
    unsigned count=0;
    for (unsigned tick=1; tick<=9; tick++) for (unsigned rate=0; rate<=7; rate++) {
        QWorld *w=NULL,*ref=NULL;
        CHECK(!qi_instantiate(ir,1,NULL,&w,NULL) && !qi_instantiate(ir,1,NULL,&ref,NULL));
        CHECK(!qw_run(w,0) && !qw_run(ref,0));
        QtPermit first,pre,next,other;
        CHECK(!qt_predict(w,0,24,NULL,&first) && first.safe==9);
        CHECK(!qt_announce(w,0,tick,1) && !qt_valid(w,&first));
        CHECK(!qt_predict(w,0,24,NULL,&pre) && pre.safe==tick && pre.end==tick);
        CHECK(!qt_announce(w,0,tick,rate) && !qt_valid(w,&pre));
        CHECK(qt_advance(w,&pre,tick)==QW_EINAPPLICABLE && qw_now(w)==0);
        CHECK(!qt_predict(w,0,24,NULL,&pre));
        CHECK(!qt_advance(w,&pre,tick) && !qt_valid(w,&pre));
        CHECK(!qw_run(ref,tick) && !qt_announce(ref,0,tick,rate));
        CHECK(!qt_predict(w,0,24,NULL,&next) && !qt_predict(ref,0,24,NULL,&other));
        CHECK(next.safe==other.safe && next.end==other.end);
        for (unsigned i=0; i<ir->nobservations; i++) {
            QtEvent x,y;
            CHECK(!qt_event(w,i,&x) && !qt_event(ref,i,&y));
            CHECK(x.hit.verdict==y.hit.verdict && x.hit.earliest==y.hit.earliest && x.hit.latest==y.hit.latest);
        }
        qw_free(w); qw_free(ref);
        count++;
    }
    CHECK(count==72);
    qi_free(ir);
    ir=t_program(
        "#Pair:#Phenomenon & {x:bool,y:bool}\np:#Pair\n"
        "a:#Observe & {path:\"p.x\"}\nb:#Observe & {path:\"p.y\"}\n"
        "one:#Timeline & {low:0,high:0,rate:1,watch:\"a\"}\n"
        "two:#Timeline & {low:0,high:0,rate:1,watch:\"b\"}\n"
        "u:#Crossing & {timeline:\"one\",level:12}\nv:#Crossing & {timeline:\"two\",level:12}\n");
    if (!ir) return;
    QWorld *w=NULL;
    CHECK(!qi_instantiate(ir,1,NULL,&w,NULL) && !qw_run(w,0));
    QtPermit x,y;
    QoStream *s=qo_subscribe(ir,1,2);
    const QoFrame *f;
    CHECK(!qt_predict(w,0,20,NULL,&x) && !qt_predict(w,1,20,NULL,&y));
    CHECK(!qo_sample(s,w,NULL,&f));
    CHECK(!qw_input_set(w,"p.x",1));
    CHECK(!qt_valid(w,&x) && qt_valid(w,&y));
    CHECK(!qo_sample(s,w,NULL,&f));
    CHECK(f->count==2 && f->changes[1].remove.event.tentative && !f->changes[1].add.event.tentative);
    CHECK(qt_advance(w,&x,1)==QW_EINAPPLICABLE && qw_now(w)==0);
    qo_unsubscribe(s);
    qw_free(w); qi_free(ir);
}

void test_interval_boundaries(void)
{
    QIr *ir=t_fixture("tests/data/observe/clock.quad");
    if (!ir) return;
    QWorld *w=NULL,*ref=NULL;
    CHECK(!qi_instantiate(ir,1,NULL,&w,NULL) && !qi_instantiate(ir,1,NULL,&ref,NULL));
    CHECK(!qw_run(w,0) && !qw_run(ref,0));
    QtLimit limit;
    CHECK(!qt_announce(w,0,4,3) && !qt_announce(ref,0,4,3));
    CHECK(!qt_limit(w,20,&limit) && limit.time==4 && limit.reason==QT_RATE_CHANGE);
    QtPermit ticket;
    CHECK(!qt_predict(w,0,20,NULL,&ticket) && !qt_advance(w,&ticket,4));
    for (unsigned i=1; i<=4; i++) CHECK(!qw_run(ref,i));
    CHECK(!qt_sample(w,0,4,qi_point(0)) && !qt_sample(ref,0,4,qi_point(0)));
    CHECK(!qt_limit(w,12,&limit) && limit.time==7 && limit.reason==QT_POSSIBLE_HIT);
    CHECK(limit.observation==qo_find(ir,"warning"));
    CHECK(!qt_predict(w,0,12,&(QInterval){0,0},&ticket) && ticket.safe==7);
    QtEvent event;
    CHECK(!qt_event(w,limit.observation,&event) && event.hit.earliest==10 && event.hit.latest==14);
    CHECK(qt_advance(w,&ticket,8)==QW_ETIME && qw_now(w)==4);
    CHECK(qt_sample(w,0,6,qi_point(7))==QW_ECONTRADICTION && qt_valid(w,&ticket));
    CHECK(!qt_advance(w,&ticket,7) && qw_now(w)==7);
    for (unsigned i=5; i<=7; i++) CHECK(!qw_run(ref,i));
    QInterval x,y;
    CHECK(!qt_range(w,0,&x,NULL) && !qt_range(ref,0,&y,NULL) && x.lo==y.lo && x.hi==y.hi);
    CHECK(qw_run(w,8)==QW_EINAPPLICABLE && qw_now(w)==7);
    CHECK(!qt_sample(w,0,12,qi_point(0)));
    CHECK(!qt_event(w,limit.observation,&event) && event.hit.verdict==QT_POSSIBLE);
    CHECK(!qt_limit(w,20,&limit) && limit.time==12 && limit.reason==QT_UNRESOLVED);
    CHECK(qw_run(w,13)==QW_EINAPPLICABLE && qw_now(w)==12);
    qw_free(w); qw_free(ref); qi_free(ir);
}
