#include "timeplan.h"

static void walks(int value,int depth,int c,int lo,int hi,int level,int hit,
                  int *first,int *last,unsigned *status)
{
    if (hit<0 && value>=level) hit=depth;
    if (depth==c) {
        if (value<lo || value>hi) return;
        if (hit<0) *status|=1;
        else {
            *status|=2;
            *first=min(*first,hit);
            *last=max(*last,hit);
        }
        return;
    }
    for (int j=-1;j<=1;j++)
        walks(value+j,depth+1,c,lo,hi,level,hit,first,last,status);
}

static void enumerate(void)
{
    unsigned checked=0, verdicts[4]={0};
    for (int l=-2;l<=2;l++) for (int h=l;h<=2;h++)
        for (int lo=-2;lo<=2;lo++) for (int hi=lo;hi<=2;hi++)
            for (int c=0;c<=6;c++) for (int t=-3;t<=3;t++) {
                int first=99,last=-1;
                unsigned status=0;
                for (int x=l;x<=h;x++) walks(x,0,c,lo,hi,t,-1,&first,&last,&status);
                Window w=event_window(l,h,c,lo,hi,t);
                Verdict expected[]={INCONSISTENT,EXCLUDED,FORCED,POSSIBLE};
                CHECK(w.verdict==expected[status]);
                if (status&2) CHECK(w.earliest==first && w.latest==last);
                checked++;
                verdicts[w.verdict]++;
            }
    printf("Temporal: %u windows checked against explicit walks, inconsistent=%u excluded=%u possible=%u forced=%u\n",
           checked,verdicts[0],verdicts[1],verdicts[2],verdicts[3]);
}

static Timeline seed(void)
{
    Timeline s={.count=1,.level={10},.rate=1};
    s.past[0]=initial(0,0,10);
    return s;
}

void time_checks(void)
{
    enumerate();
    unsigned interruptions=0;
    for (int t=1;t<=9;t++) for (int rate=0;rate<8;rate++) {
        Timeline s=seed(), ref=seed();
        Forecast original,next,fresh;
        CHECK(issue(&s,24,NULL,&original) && original.safe==9);
        uint64_t stale=s.certificate;
        CHECK(announce(&s,t,rate));
        CHECK(!skip(&s,stale,t) && s.now==0);
        CHECK(issue(&s,24,NULL,&next) && next.safe==t && next.end==t);
        CHECK(!skip(&s,s.certificate,t+1) && skip(&s,s.certificate,t));
        CHECK(s.rate==rate && !s.certificate && !s.pending);
        CHECK(announce(&ref,t,rate) && sample_time(&ref,t,-t,t));
        CHECK(issue(&s,24,NULL,&next) && issue(&ref,24,NULL,&fresh));
        CHECK(next.safe==fresh.safe && next.event[0].verdict==fresh.event[0].verdict);
        CHECK(next.event[0].earliest==fresh.event[0].earliest && next.event[0].latest==fresh.event[0].latest);
        if (rate && next.safe<24) CHECK(!skip(&s,s.certificate,next.safe+1) && s.now==t);
        interruptions++;
    }
    Timeline s=seed();
    Forecast f;
    CHECK(issue(&s,12,(int[]){0,0},&f) && f.event[0].verdict==EXCLUDED);
    CHECK(f.safe==9 && !skip(&s,s.certificate,10));
    CHECK(issue(&s,1,(int[]){9,10},&f) && !s.certificate && f.event[0].verdict==INCONSISTENT);
    CHECK(!sample_time(&s,1,9,10) && s.now==0);
    CHECK(sample_time(&s,20,0,0));
    CHECK(!s.past[0].forced && s.past[0].cut==0);
    CHECK(issue(&s,23,NULL,&f) && f.safe==20);
    CHECK(announce(&s,25,2) && announce(&s,22,1) && announce(&s,22,4));
    CHECK(s.pending==2 && !sample_time(&s,23,0,0));
    CHECK(sample_time(&s,22,0,0) && s.rate==4 && s.pending==1);
    printf("Temporal: %u interrupted forecasts matched fresh runs, stale and unsafe advances refused\n",interruptions);
}
