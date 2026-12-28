#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#include "scale.h"
#include "parallel.h"
#include <inttypes.h>
#include <time.h>

enum { ROUNDS=5 };
typedef struct {
    Policy mode;
    unsigned workers;
    Engine *engine;
    Team *team;
    uint64_t setup[ROUNDS],elapsed[ROUNDS],*times;
    uint64_t work,peak_work,promotions,peak_promotion_work,peak_promotion_ns,late,over,changes,derived;
    size_t payload,bytes;
} Method;

uint64_t monotonic_ns(void)
{
    struct timespec t;
#ifdef CLOCK_MONOTONIC_RAW
    CHECK(!clock_gettime(CLOCK_MONOTONIC_RAW,&t));
#else
    CHECK(!clock_gettime(CLOCK_MONOTONIC,&t));
#endif
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}

static bool start(Method *v,const Model *m,const Proof *p)
{
    if (v->workers==1) v->engine=start_engine(m,p,v->mode);
    else v->team=team_new(m,p,v->mode,v->workers);
    return v->engine || v->team;
}

static void stop(Method *v)
{
    if (v->engine) stop_engine(v->engine);
    if (v->team) team_free(v->team);
    v->team=NULL;
    v->engine=NULL;
}

static bool evaluate_action(Method *v,const Action *a,Frame *f)
{
    char why[192];
    bool ok=v->team ? team_execute(v->team,&a->request,f,why,sizeof why):
                      execute(v->engine,&a->request,f,why,sizeof why);
    if (!ok) fprintf(stderr,"line %u refused: %s\n",a->line,why);
    return ok;
}

/* Consume every signed row in order, including empty revisions.
 * Equality of these checksums only checks repeatability during timing. */
static uint64_t deliver(uint64_t h,const Frame *f)
{
    h=h*31+f->revision;
    h=h*31+f->tick;
    h=h*31+f->fields;
    h=h*31+f->count;
    for (unsigned i=0;i<f->count;i++) {
        Delta d=f->changes[i];
        h=h*31+d.lane;
        h=h*31+d.remove;
        h=h*31+d.add;
    }
    for (unsigned i=0;i<f->nrelations;i++) {
        RuleChange d=f->relations[i];
        for (const unsigned char *p=(const unsigned char *)d.name;*p;p++) h=h*31+*p;
        h=h*31+d.arc;
        h=h*31+d.change;
    }
    return h;
}

static void record_cost(Method *v,const Frame *f,const Scale *config)
{
    size_t payload=v->team ? team_payload(v->team):retained(v->engine);
    size_t bytes=v->team ? team_allocated(v->team):allocated(v->engine);
    if (f && f->switch_bytes>payload) {
        bytes+=f->switch_bytes-payload;
        payload=f->switch_bytes;
    }
    if (v->payload<payload) v->payload=payload;
    if (v->bytes<bytes) v->bytes=bytes;
    if (!f) return;
    uint64_t work=f->transitions+f->map_work+f->validations+f->guard_work;
    v->work+=work;
    if (work>v->peak_work) v->peak_work=work;
    if (f->promoted) {
        v->promotions++;
        if (work>v->peak_promotion_work) v->peak_promotion_work=work;
    }
    v->changes+=f->count;
    v->derived+=f->nrelations;
    if (config->budget_bytes && bytes>config->budget_bytes) v->over++;
}

/* Check the serial control against a grounded world. Compare all
 * methods with that control on the same revision, before timing. */
static bool preflight(const Model *m,const Proof *p,const Action *a,size_t n,const Scale *config,
                      Method *v,unsigned count,uint64_t *digest)
{
    Reference *r=start_reference(m);
    if (!r) return false;
    bool ok=true;
    for (unsigned i=0;i<count;i++) {
        if (!start(&v[i],m,p)) { ok=false; break; }
        record_cost(&v[i],NULL,config);
    }
    for (size_t j=0;ok && j<n;j++) {
        Frame ref;
        if (!evaluate_action(v,&a[j],&ref)) { ok=false; break; }
        compare_reference(r,&a[j].request,v->engine,&ref);
        record_cost(v,&ref,config);
        *digest=deliver(*digest,&ref);
        for (unsigned i=1;i<count;i++) {
            Frame f;
            CHECK(evaluate_action(&v[i],&a[j],&f));
            if (v[i].team) compare_team(v[i].team,&f,v->engine,&ref,r);
            else compare_serial(v[i].engine,&f,v->engine,&ref,r);
            record_cost(&v[i],&f,config);
        }
    }
    for (unsigned i=0;i<count;i++) stop(&v[i]);
    stop_reference(r);
    return ok;
}

static bool trial(Method *v,const Model *m,const Proof *p,const Action *a,size_t n,
                  const Scale *config,unsigned round,uint64_t expected)
{
    uint64_t then=monotonic_ns();
    if (!start(v,m,p)) return false;
    uint64_t begin=monotonic_ns(),digest=0;
    v->setup[round]=begin-then;
    for (size_t i=0;i<n;i++) {
        Frame frame;
        uint64_t before=monotonic_ns();
        CHECK(evaluate_action(v,&a[i],&frame));
        digest=deliver(digest,&frame);
        uint64_t cost=monotonic_ns()-before;
        v->times[round*n+i]=cost;
        if (frame.promoted && cost>v->peak_promotion_ns) v->peak_promotion_ns=cost;
        if (config->budget_us && cost>(uint64_t)config->budget_us*1000) v->late++;
    }
    v->elapsed[round]=monotonic_ns()-begin;
    CHECK(digest==expected);
    stop(v);
    return true;
}

static int ascending(const void *a,const void *b)
{
    uint64_t x=*(const uint64_t *)a,y=*(const uint64_t *)b;
    return (x>y)-(x<y);
}

static void summary(Method *v,size_t n)
{
    size_t total=ROUNDS*n;
    qsort(v->setup,ROUNDS,sizeof(uint64_t),ascending);
    qsort(v->elapsed,ROUNDS,sizeof(uint64_t),ascending);
    qsort(v->times,total,sizeof(uint64_t),ascending);
    printf("%s,%u,%.3f,%.3f,%.3f",policy_name[v->mode],v->workers,v->setup[ROUNDS/2]/1000.,
           v->elapsed[ROUNDS/2]/1e6,v->elapsed[ROUNDS/2]/(1000.*n));
    const size_t percentiles[]={50,95,99,100};
    for (unsigned i=0;i<4;i++)
        printf(",%.3f",v->times[(total*percentiles[i]+99)/100-1]/1000.);
    printf(",%" PRIu64 ",%" PRIu64 ",%zu,%zu,%" PRIu64 ",%" PRIu64 ",%.3f,%" PRIu64 ",%" PRIu64
           ",%" PRIu64 ",%" PRIu64 "\n",v->work,v->peak_work,v->payload,v->bytes,v->promotions,
           v->peak_promotion_work,v->peak_promotion_ns/1000.,v->late,v->over,v->changes,v->derived);
}

/* Count changed packets independently of their default and exception
 * encoding. A new default can preserve the entire previous vector. */
static size_t differences(const Request *a,const Request *b,size_t lanes)
{
    if (!a) return 0;
    unsigned i=0,j=0;
    size_t changed=0;
    while (i<a->count || j<b->count) {
        unsigned left=i<a->count ? a->patch[i].lane:MAX_LANES;
        unsigned right=j<b->count ? b->patch[j].lane:MAX_LANES;
        unsigned x=left<=right ? a->patch[i++].symbol:a->base;
        unsigned y=right<=left ? b->patch[j++].symbol:b->base;
        changed+=x!=y;
        lanes--;
    }
    return changed+(a->base!=b->base ? lanes:0);
}

bool scale(const Model *m,const Proof *p,const Action *actions,size_t n,const Scale *config)
{
    if (!n || config->workers>m->lanes) {
        fprintf(stderr,"scale requires a nonempty workload and at least one lane per worker\n");
        return false;
    }
    Method v[2*POLICIES]={0};
    const Policy modes[]={CONTINUOUS,INCREMENTAL,DEFERRED,COMPOSED,AUTO};
    unsigned count=0;
    for (unsigned pass=0;pass<(config->workers>1 ? 2u:1u);pass++) {
        for (unsigned i=0;i<POLICIES;i++) {
            Policy mode=modes[i];
            if (mode==DEFERRED && p->blocked) continue;
            if (mode==COMPOSED && (m->readings || p->branching || (m->initial&(m->initial-1)))) continue;
            v[count++]=(Method){.mode=mode,.workers=pass ? config->workers:1};
        }
    }
    uint64_t digest=0,begin=monotonic_ns();
    if (!preflight(m,p,actions,n,config,v,count,&digest)) return false;
    uint64_t verified=monotonic_ns()-begin;
    size_t steps=0,edits=0,blocks=0,changed=0;
    const Request *previous=NULL;
    for (size_t i=0;i<n;i++) if (actions[i].request.step) {
        const Request *in=&actions[i].request;
        steps++;
        changed+=differences(previous,in,m->lanes);
        previous=in;
        edits+=in->count;
        for (unsigned j=0;j<in->count;j++)
            if (!j || in->patch[j].lane/64!=in->patch[j-1].lane/64) blocks++;
    }
    printf("# lanes=%u revisions=%zu steps=%zu patches=%zu blocks=%zu changed_inputs=%zu rounds=%u budget_us=%u budget_bytes=%u"
           " compile_us=%.3f parse_us=%.3f verification_ms=%.3f verified=yes\n",
           m->lanes,n,steps,edits,blocks,changed,ROUNDS,config->budget_us,config->budget_bytes,
           config->compile_ns/1000.,config->parse_ns/1000.,verified/1e6);
    for (unsigned i=0;i<count;i++) {
        v[i].times=calloc(n,ROUNDS*sizeof(uint64_t));
        CHECK(v[i].times);
    }
    bool ok=true;
    for (unsigned r=0;r<ROUNDS && ok;r++) for (unsigned i=0;i<count;i++) {
        if (!trial(&v[(3*r+i)%count],m,p,actions,n,config,r,digest)) { ok=false; break; }
    }
    if (ok) {
        puts("method,workers,setup_us,elapsed_ms,mean_us,p50_us,p95_us,p99_us,max_us,work,peak_work,"
             "payload_B,engine_B,promotions,promotion_work,promotion_us,late,over_bytes,changes,rule_changes");
        for (unsigned i=0;i<count;i++) summary(&v[i],n);
    }
    for (unsigned i=0;i<count;i++) free(v[i].times);
    return ok;
}
