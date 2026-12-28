#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#include "quad/observe.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define REQUIRE(test) do { if (!(test)) { fprintf(stderr,"baseline: %s at %d\n",#test,__LINE__); exit(1); } } while (0)
enum { STEPS = 128, TRIALS = 5 };
typedef struct {
    uint64_t parse, setup, step, sample, delivery, work, changes, edits, reads, peak, hash;
    uint64_t cost[STEPS];
} Stats;

static uint64_t now(void)
{
    struct timespec t;
#ifdef CLOCK_MONOTONIC_RAW
    REQUIRE(!clock_gettime(CLOCK_MONOTONIC_RAW, &t));
#else
    REQUIRE(!clock_gettime(CLOCK_MONOTONIC, &t));
#endif
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static int ascending(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x>y)-(x<y);
}

/* Even the full scan uses the compiled handles. The source generator
 * can also emit an ordinary file for the production CLI. */
static char *source(unsigned n, bool coupled)
{
    size_t room = 512 + 180*n;
    char *s = malloc(room);
    REQUIRE(s);
    size_t used = (size_t)snprintf(s, room,
        "#Bit: #Phenomenon & {x:bool, y:bool, law:.y == !.x}\n"
        "#Wire: #Port & {v:bool}\n"
        "#Origin: #Phenomenon & {x:bool, out:#Wire & {v:.x}}\n"
        "#Sink: #Phenomenon & {input:#Wire, y:bool, law:.y == !.input.v}\n");
    for (unsigned i = 0; i < n; i++) {
        if (coupled) used += (size_t)snprintf(s+used, room-used,
            "p%04u:#Origin & {x:false}\ns%04u:#Sink & {input:p%04u.out}\n",i,i,i);
        else used += (size_t)snprintf(s+used, room-used,"p%04u:#Bit & {x:false}\n",i);
        REQUIRE(used < room);
        used += (size_t)snprintf(s+used, room-used,
            "q%04u:#Observe & {path:\"%c%04u.y\"}\n",i,coupled?'s':'p',i);
        REQUIRE(used < room);
    }
    return s;
}

static Stats run(unsigned n, bool coupled, unsigned demand, unsigned edits, bool scatter,
                 bool full, bool verify, bool damage, uint64_t *hashes)
{
    Stats s = {0};
    char *text = source(n,coupled);
    const char *name = "generated.quad", *input = text;
    char *diag = NULL;
    uint64_t t = now();
    QIr *ir = qi_compile(&name,&input,1,NULL,&diag);
    s.parse = now()-t;
    if (!ir) fprintf(stderr,"%s",diag);
    REQUIRE(ir && ir->nobservations == n);
    free(diag);
    free(text);
    t = now();
    QWorld *w = NULL;
    REQUIRE(qi_instantiate(ir, 37, NULL, &w, NULL) == QW_OK && qw_run(w,0) == QW_OK);
    QoStream *stream = qo_subscribe(ir, 1, 2);
    QoReplica *reader = qo_replica(ir, 1);
    bool *mask = calloc(n, sizeof *mask), *bits = calloc(n,sizeof *bits);
    REQUIRE(mask && bits && reader && stream);
    qo_force_scan(stream, full);
    for (unsigned i = 0; i < demand; i++) mask[i*n/demand] = true;
    s.setup = now()-t;
    for (unsigned step = 0; step < STEPS; step++) {
        uint64_t before = now(), initial = qn_runs(qw_network(w));
        for (unsigned k = 0; k < edits; k++) {
            unsigned id = scatter ? k*(n/edits) + (step*7)%(n/edits) : (step*edits + k)%n;
            bits[id] = !bits[id];
            char path[48];
            snprintf(path,sizeof path,"p%04u.x",id);
            REQUIRE(qw_input_set(w,path,bits[id] ? 2 : 1) == QW_OK);
            s.edits++;
        }
        REQUIRE(qw_run(w,step+1) == QW_OK);
        uint64_t sampled = now();
        const QoFrame *f;
        REQUIRE(qo_sample(stream,w,mask,&f) == QW_OK);
        uint64_t emitted = now();
        REQUIRE(qo_apply(reader,f) == QW_OK);
        for (uint32_t i = 0; i < f->count; i++) {
            const QoChange *c = &f->changes[i];
            s.hash = s.hash*31 + c->field;
            s.hash = s.hash*31 + c->remove.truth;
            s.hash = s.hash*31 + c->add.truth;
        }
        uint64_t done = now();
        s.cost[step] = done-before;
        s.step += sampled-before;
        s.sample += emitted-sampled;
        s.delivery += done-emitted;
        s.reads += f->reads;
        s.changes += f->count;
        s.work += qn_runs(qw_network(w))-initial;
        if (qo_storage(stream)>s.peak) s.peak=qo_storage(stream);
        if (!verify) continue;
        if (full) hashes[step] = qw_hash(w);
        else REQUIRE(qw_hash(w) == hashes[step]);
        if (damage && step == 17) bits[0] = !bits[0];
        for (unsigned j = 0; j < n; j++) {
            const QoValue *v = qo_at(reader,j);
            if (mask[j]) REQUIRE(v->kind == QO_TRUTH && v->truth == (bits[j] ? QO_FALSE : QO_TRUE));
            else REQUIRE(v->kind == QO_ABSENT);
        }
    }
    qo_release(reader); qo_unsubscribe(stream);
    free(mask); free(bits);
    qw_free(w); qi_free(ir);
    return s;
}

static void scenario(unsigned n, bool coupled, unsigned demand, unsigned edits, bool scatter, bool damage)
{
    uint64_t hashes[STEPS] = {0};
    Stats ref = run(n,coupled,demand,edits,scatter,true,true,false,hashes);
    Stats fast = run(n,coupled,demand,edits,scatter,false,true,damage,hashes);
    REQUIRE(ref.hash == fast.hash && ref.changes == fast.changes);
    Stats data[2][TRIALS];
    for (unsigned t = 0; t < TRIALS; t++) {
        for (unsigned j = 0; j < 2; j++) {
            unsigned full = (j+t)%2;
            Stats s = run(n,coupled,demand,edits,scatter,full,false,false,hashes);
            REQUIRE(s.hash == ref.hash && s.changes == ref.changes);
            data[full][t]=s;
        }
    }
    for (unsigned full = 0; full < 2; full++) {
        uint64_t cost[STEPS*TRIALS], total[TRIALS];
        for (unsigned t = 0; t < TRIALS; t++) {
            Stats *s = &data[full][t];
            total[t] = s->step+s->sample+s->delivery;
            memcpy(cost+t*STEPS,s->cost,sizeof s->cost);
        }
        qsort(cost,STEPS*TRIALS,sizeof *cost,ascending);
        qsort(total,TRIALS,sizeof *total,ascending);
        Stats *s = data[full];
        while (s->step+s->sample+s->delivery != total[TRIALS/2]) s++;
        printf("%u,%u,%u,%s,%s,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
               ",%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n",
               n,coupled,demand,scatter?"scatter":"cluster",full?"scan":"incremental",
               s->edits,s->work,s->reads,s->changes,s->peak,
               s->parse/1e3,s->setup/1e3,s->step/(1e3*STEPS),s->sample/(1e3*STEPS),
               s->delivery/(1e3*STEPS),total[TRIALS/2]/(1e3*STEPS),cost[STEPS*TRIALS/2-1]/1e3,
               cost[(STEPS*TRIALS*95+99)/100-1]/1e3,cost[(STEPS*TRIALS*99+99)/100-1]/1e3,
               cost[STEPS*TRIALS-1]/1e3);
    }
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1],"--source")) {
        char *text = source(8,true);
        fputs(text,stdout);
        free(text);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1],"--damage")) {
        scenario(8,true,8,1,false,true);
        return 0;
    }
    if (argc != 1) return 2;
    puts("population,coupled,demand,locality,method,edits,propagators,reads,changes,stream_B,"
         "compile_us,setup_us,step_us,sample_us,delivery_us,mean_us,p50_us,p95_us,p99_us,max_us");
    for (unsigned n = 8; n <= 512; n *= 8) {
        scenario(n,false,n,1,false,false);
        scenario(n,true,2,1,false,false);
        scenario(n,true,n,n/8,false,false);
        scenario(n,true,n,n/8,true,false);
    }
    return 0;
}
