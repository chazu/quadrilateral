#include "lab.h"
#include "../observations/watch.h"
#include <time.h>

enum { N=32, METHODS=4, WARM=64, STEPS=1024, TRIALS=7 };
typedef struct { unsigned reads,changes; uint64_t checksum; } Result;

static double now(void)
{
    struct timespec t;
    CHECK(clock_gettime(CLOCK_MONOTONIC,&t)==0);
    return t.tv_sec+1e-9*t.tv_nsec;
}

static double run(const Plan *p,unsigned method,unsigned writes,bool fanout,bool verify,Result *r)
{
    QWorld *w;
    WORLD(qi_instantiate(p->ir,1,NULL,&w,NULL));
    WORLD(qw_run(w,0));
    Stream s;
    CHECK(subscribe(&s,p,w));
    if (method&2) index_cells(&s);
    bool log=method&1;
    if (!log) qw_log_changes(w,false);
    View v=s.last;
    Frame initial=sample(&s,true);
    CHECK(apply_frame(&v,&initial));
    char path[N][32];
    unsigned value[N];
    for (unsigned i=0;i<N;i++) {
        snprintf(path[i],sizeof path[i],"in%02u.value",i);
        value[i]=3;
    }
    double begin=0;
    for (unsigned t=0;t<WARM+STEPS;t++) {
        if (t==WARM) begin=now();
        WORLD(qw_run(w,t+1));
        for (unsigned j=0;j<writes;j++) {
            unsigned i=fanout ? 0:(t*13+j*7)%N;
            value[i]=1+value[i]%3;
            WORLD(qw_input_set(w,path[i],value[i]));
        }
        Frame frame=sample(&s,!log);
        CHECK(apply_frame(&v,&frame));
        if (log) qw_changes_discard(w,UINT64_MAX);
        if (verify) for (unsigned i=0;i<N;i++) {
            const char *truth[]={NULL,"true","false","unknown"};
            CHECK(v.values[i].tag==SYMBOL && !strcmp(v.values[i].symbol,truth[value[fanout ? 0:i]]));
        }
        if (t<WARM) continue;
        r->reads+=frame.reads;
        r->changes+=frame.count;
        for (unsigned j=0;j<frame.count;j++) {
            unsigned i=frame.pair[j].key;
            r->checksum=r->checksum*31+i*256+v.values[i].symbol[0];
        }
    }
    double elapsed=now()-begin;
    CHECK(v.revision==WARM+STEPS+1 && v.time==WARM+STEPS);
    qw_free(w);
    return elapsed*1e6/STEPS;
}

static double median(double *v)
{
    for (unsigned i=1;i<TRIALS;i++) for (unsigned j=i;j && v[j]<v[j-1];j--) {
        double t=v[j];
        v[j]=v[j-1];
        v[j-1]=t;
    }
    return v[TRIALS/2];
}

static void compare(bool fanout,bool bench)
{
    Buf extra={0};
    for (unsigned i=0;i<N;i++) {
        qf_buf_printf(&extra,"in%02u: #Input\nout%02u: #Output & { wire: in%02u.wire }\n",
                      i,i,fanout ? 0:i);
        qf_buf_printf(&extra,"read%02u: #Truth & {path:\"out%02u.reversed\"}\n",i,i);
    }
    Front *f=load_source("proto/interfaces/cost.quad",extra.s);
    qf_buf_free(&extra);
    QIr *ir=qf_elaborate(f,NULL);
    if (!ir) diagnostics(f);
    Plan p;
    CHECK(ir && compile_plan(f,ir,&p) && p.count==N);
    unsigned loads[]={1,8,32};
    for (unsigned k=0;k<(fanout ? 1:3);k++) {
        unsigned writes=loads[k];
        Result expected[METHODS]={0};
        for (unsigned m=0;m<METHODS;m++) {
            run(&p,m,writes,fanout,true,&expected[m]);
            CHECK(expected[m].changes==STEPS*(fanout ? N:writes));
            CHECK(expected[m].reads==((m&1) ? expected[m].changes:STEPS*N));
            CHECK(expected[m].checksum==expected[0].checksum);
        }
        if (!bench) continue;
        double times[METHODS][TRIALS];
        for (unsigned trial=0;trial<TRIALS;trial++) for (unsigned pass=0;pass<METHODS;pass++) {
            unsigned m=(trial+pass)%METHODS;
            Result r={0};
            times[m][trial]=run(&p,m,writes,fanout,false,&r);
            CHECK(r.reads==expected[m].reads && r.changes==expected[m].changes && r.checksum==expected[m].checksum);
        }
        printf("Observation cost writes=%u fanout=%u changed=%u us names=%.3f log=%.3f "
               "cells=%.3f cells_log=%.3f\n",writes,fanout,expected[0].changes,
               median(times[0]),median(times[1]),median(times[2]),median(times[3]));
    }
    qi_free(ir);
    qf_free(f);
}

void cost(void)
{
    bool bench=getenv("QUAD_INTERFACE_BENCH")!=NULL;
    compare(false,bench);
    compare(true,bench);
    puts("Observation cost: all 32 keys agree across 16 execution and demand combinations");
}
