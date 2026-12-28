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
