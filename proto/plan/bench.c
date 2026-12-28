#include "bench.h"
#include "reference.h"
#include <inttypes.h>
#include <time.h>

enum { TRIALS=7 };

typedef struct {
    uint64_t steps[POLICIES], changes, work, burst, digest;
    size_t state, allocated;
} Sample;

static double now(void)
{
    struct timespec t;
#ifdef CLOCK_MONOTONIC_RAW
    CHECK(!clock_gettime(CLOCK_MONOTONIC_RAW,&t));
#else
    CHECK(!clock_gettime(CLOCK_MONOTONIC,&t));
#endif
    return t.tv_sec+1e-9*t.tv_nsec;
}

/* Consume the signed rows as a downstream reader would. The reference
 * pass checks every answer before timing the identical workload. */
static bool trial(const Model *m,const Proof *p,const Action *actions,size_t count,
                  Policy mode,Sample *sample,double *micros)
{
    Engine *e=start_engine(m,p,mode);
    CHECK(e);
    Reference *oracle=micros ? NULL:start_reference(m);
    if (!micros && !oracle) { stop_engine(e); return false; }
    *sample=(Sample){.state=retained(e),.allocated=allocated(e)};
    double begin=now();
    bool ok=true;
    for (size_t i=0;i<count;i++) {
        const Request *in=&actions[i].request;
        Frame f;
        char why[128];
        if (!execute(e,in,&f,why,sizeof why)) {
            fprintf(stderr,"line %u refused: %s\n",actions[i].line,why);
            ok=false;
            break;
        }
        if (oracle) compare_reference(oracle,in,e,&f);
        if (in->step && f.policy!=COMPOSED) sample->steps[f.policy]++;
        for (unsigned i=CONTINUOUS;i<=DEFERRED;i++) sample->steps[i]+=f.parts[i];
        sample->changes+=f.count;
        uint64_t work=f.transitions+f.map_work+f.validations+f.guard_work;
        sample->work+=work;
        if (work>sample->burst) sample->burst=work;
        if (f.switch_bytes>sample->state) sample->state=f.switch_bytes;
        if (f.switch_bytes) {
            size_t peak=allocated(e)-retained(e)+f.switch_bytes;
            if (peak>sample->allocated) sample->allocated=peak;
        }
        if (retained(e)>sample->state) sample->state=retained(e);
        if (allocated(e)>sample->allocated) sample->allocated=allocated(e);
        sample->digest=sample->digest*31+f.tick+f.count+f.fields;
        for (unsigned j=0;j<f.nrelations;j++)
            sample->digest=sample->digest*31+f.relations[j].arc+f.relations[j].change;
        for (unsigned j=0;j<f.count;j++) {
            Delta d=f.changes[j];
            sample->digest=sample->digest*31+d.lane;
            sample->digest=sample->digest*31+d.remove;
            sample->digest=sample->digest*31+d.add;
        }
    }
    if (micros) *micros=(now()-begin)*1e6/count;
    stop_reference(oracle);
    stop_engine(e);
    return ok;
}

static double median(double *v)
{
    for (unsigned i=1;i<TRIALS;i++) for (unsigned j=i;j && v[j]<v[j-1];j--) {
        double a=v[j];
        v[j]=v[j-1];
        v[j-1]=a;
    }
    return v[TRIALS/2];
}

bool benchmark(const Model *m,const Proof *p,const Action *actions,size_t count)
{
    if (!count) { fprintf(stderr,"bench requires a nonempty trace\n"); return false; }
    Sample samples[POLICIES];
    double times[POLICIES][TRIALS];
    unsigned modes[POLICIES]={AUTO,CONTINUOUS,INCREMENTAL};
    unsigned n=3;
    if (!p->blocked) modes[n++]=DEFERRED;
    if (!p->branching && !m->readings && !(m->initial&(m->initial-1))) modes[n++]=COMPOSED;
    for (unsigned k=0;k<n;k++) {
        unsigned mode=modes[k];
        if (!trial(m,p,actions,count,mode,&samples[mode],NULL)) return false;
        CHECK(samples[mode].digest==samples[AUTO].digest);
        CHECK(samples[mode].changes==samples[AUTO].changes);
    }
    for (unsigned j=0;j<TRIALS;j++) for (unsigned i=0;i<n;i++) {
        unsigned mode=modes[(i+j)%n];
        Sample sample;
        CHECK(trial(m,p,actions,count,mode,&sample,&times[mode][j]));
        CHECK(sample.digest==samples[mode].digest && sample.work==samples[mode].work);
    }
    printf("lanes=%u revisions=%zu changed_lanes=%" PRIu64 " verified=yes trials=%u\n",
           m->lanes,count,samples[AUTO].changes,TRIALS);
    for (unsigned k=0;k<n;k++) {
        unsigned i=modes[k];
        Sample *s=&samples[i];
        printf("%-11s us/revision=%9.3f work=%" PRIu64 " max_work=%" PRIu64
               " peak_state=%zu peak_engine=%zu steps=%" PRIu64 "/%" PRIu64 "/%" PRIu64 "\n",
               policy_name[i],median(times[i]),s->work,s->burst,s->state,s->allocated,
               s->steps[CONTINUOUS],s->steps[INCREMENTAL],s->steps[DEFERRED]);
    }
    if (p->blocked) printf("deferred    refused: %s\n",p->blocked);
    return true;
}
