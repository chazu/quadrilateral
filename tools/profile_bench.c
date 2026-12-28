#include "plan_bench.h"
#include "observe/symbolic.h"
#include "quad/word.h"

/* These comparisons have different requests. Only compare times or
 * work within a family. Each method must reproduce every projection
 * before the timed trials begin. */
typedef struct {
    const char *name;
    uint64_t times[STEPS*ROUNDS], setup[ROUNDS], elapsed[ROUNDS];
    uint64_t work, scans, promotions, worst, late, hash;
    size_t retained, scratch;
} Stats;
typedef struct { unsigned target, rank; uint64_t state; } Answer;
typedef struct {
    QxRequest word[STEPS];
    QxPacket affine[STEPS];
    Answer answers[STEPS];
    unsigned gap;
    QIr *ir;
} Trace;
typedef void (*Run)(Trace *,unsigned,Stats *,unsigned,bool);

static int ascending(const void *a, const void *b)
{
    uint64_t x=*(const uint64_t *)a,y=*(const uint64_t *)b;
    return (x>y)-(x<y);
}

static void cost(Stats *s, uint64_t elapsed, unsigned round, unsigned i, bool promote)
{
    s->times[round*STEPS+i]=elapsed;
    if (promote && elapsed>s->worst) s->worst=elapsed;
    s->late+=elapsed>1000*BUDGET_US;
}

static void compare(const char *family, Trace *t, const char **names, unsigned n, Run run)
{
    Stats data[4]={0};
    for (unsigned i=0; i<n; i++) {
        data[i].name=names[i];
        run(t,i,data+i,0,true);
        REQUIRE(data[i].hash==data[0].hash);
    }
    for (unsigned round=0; round<ROUNDS; round++)
        for (unsigned j=0; j<n; j++) {
            unsigned i=(j+round)%n;
            run(t,i,data+i,round,false);
        }
    for (unsigned i=0; i<n; i++) {
        Stats *s=data+i;
        qsort(s->times,STEPS*ROUNDS,sizeof(uint64_t),ascending);
        qsort(s->setup,ROUNDS,sizeof(uint64_t),ascending);
        qsort(s->elapsed,ROUNDS,sizeof(uint64_t),ascending);
        double us=s->elapsed[ROUNDS/2]/1000.;
        printf("%s,%s,%u,%u,%.3f,%.3f,%.3f",family,s->name,STEPS,ROUNDS,s->setup[ROUNDS/2]/1000.,us/1000.,us/STEPS);
        unsigned ranks[]={50,95,99,100};
        for (unsigned j=0; j<4; j++) printf(",%.3f",s->times[(STEPS*ROUNDS*ranks[j]+99)/100-1]/1000.);
        printf(",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%.3f,%zu,%zu,%" PRIu64 ",%" PRIx64 ",yes\n",
               s->work,s->scans,s->promotions,s->worst/1000.,s->retained,s->scratch,s->late,s->hash);
    }
}

static QIr *fixture(const char *name)
{
    char buf[32768];
    FILE *in=fopen(name,"rb");
    REQUIRE(in);
    size_t n=fread(buf,1,sizeof buf-1,in);
    REQUIRE(!ferror(in) && feof(in));
    fclose(in);
    buf[n]=0;
    char *error=NULL;
    const char *src=buf;
    QIr *ir=qi_compile(&name,&src,1,NULL,&error);
    if (!ir) fprintf(stderr,"%s",error);
    free(error);
    REQUIRE(ir);
    return ir;
}

static void words(Trace *t, unsigned method, Stats *s, unsigned round, bool check)
{
    uint64_t start=bench_ns(), hash=0;
    QxSession *session=NULL;
    unsigned sites=t->ir->word->sites;
    REQUIRE(!qx_open(t->ir,&(QpOptions){.policy=method},check,&session));
    uint64_t begin=bench_ns();
    s->setup[round]=begin-start;
    for (unsigned i=0; i<STEPS; i++) {
        uint64_t before=bench_ns();
        const QxFrame *f=NULL;
        REQUIRE(!qx_request(session,t->word+i,&f));
        hash=31*hash+f->revision;
        hash=31*hash+f->watch;
        hash=31*hash+f->value;
        if (f->all) for (unsigned j=0; j<sites; j++) hash=31*hash+f->all[j];
        if (!check) cost(s,bench_ns()-before,round,i,f->restored!=0);
        else {
            s->work+=f->work;
            s->scans+=f->scans;
            s->promotions+=f->restored!=0;
            if (s->retained<f->retained) s->retained=f->retained;
            if (s->scratch<f->transient) s->scratch=f->transient;
        }
    }
    s->elapsed[round]=bench_ns()-begin;
    if (check) s->hash=hash;
    else REQUIRE(hash==s->hash);
    qx_close(session);
}

static Answer dual_answer(const QiAffine *a, const QxDual *d)
{
    uint64_t form=a->target&((UINT64_C(1)<<a->width)-1);
    unsigned bit=(a->target>>QX_BIAS)&1;
    for (unsigned j=0; j<d->n; j++) {
        QxEquation r=d->row[j];
        if (form&(r.y&-r.y)) { form^=r.y; bit^=r.rhs; }
    }
    Answer result={form ? QX_UNKNOWN : bit,a->width-d->n,0};
    if (!result.rank) for (unsigned j=d->n; j--;) {
        QxEquation r=d->row[j];
        if ((unsigned)__builtin_parityll(result.state&r.y)!=r.rhs) result.state|=r.y&-r.y;
    }
    return result;
}

static void affine(Trace *t, unsigned method, Stats *s, unsigned round, bool check)
{
    const QiAffine *a=t->ir->affine;
    uint64_t start=bench_ns(), hash=0;
    QxBelief b;
    QxDual d;
    if (method) REQUIRE(!qx_begin(a,&b));
    else d=(QxDual){0};
    uint64_t begin=bench_ns();
    s->setup[round]=begin-start;
    s->retained=method ? sizeof b : sizeof d;
    for (unsigned i=0; i<STEPS; i++) {
        uint64_t before=bench_ns();
        QxPacket p=t->affine[i];
        Answer result;
        if (method) {
            REQUIRE(!qx_update(a,&b,i!=0,p.command,p.reading));
            result=(Answer){qx_target(a,&b),b.diff.n,b.diff.n ? 0 : b.point};
            if (check) {
                Answer ref=t->answers[i];
                REQUIRE(result.rank==ref.rank && result.state==ref.state && result.target==ref.target);
                s->work=b.work;
            }
        } else {
            if (check) s->work+=d.n+(i ? a->width+(p.command!=QX_UNKNOWN) : 0)+(p.reading!=QX_UNKNOWN);
            REQUIRE(!qx_eliminate(&d,a,i!=0,p.command,p.reading));
            result=dual_answer(a,&d);
            if (check) t->answers[i]=result;
        }
        hash=hash*31+result.target;
        hash=hash*31+result.rank;
        hash=hash*31+result.state;
        if (!check) cost(s,bench_ns()-before,round,i,false);
    }
    s->elapsed[round]=bench_ns()-begin;
    if (check) s->hash=hash;
    else REQUIRE(hash==s->hash);
}

static void timeline(Trace *t, unsigned method, Stats *s, unsigned round, bool check)
{
    uint64_t start=bench_ns(), hash=0;
    QWorld *w=NULL;
    REQUIRE(!qi_instantiate(t->ir,1,NULL,&w,NULL) && !qw_run(w,0));
    uint64_t begin=bench_ns();
    s->setup[round]=begin-start;
    s->retained=qt_storage(w);
    for (unsigned i=0; i<STEPS; i++) {
        uint64_t before=bench_ns();
        int64_t until=(i+1)*t->gap;
        if (!method) {
            for (unsigned j=0; j<t->gap; j++) REQUIRE(!qw_run(w,qw_now(w)+1));
        } else if (method==1) REQUIRE(!qw_run(w,until));
        else {
            QtPermit ticket;
            REQUIRE(!qt_predict(w,0,until,NULL,&ticket) && ticket.safe==until);
            REQUIRE(!qt_advance(w,&ticket,until));
        }
        QInterval range;
        uint32_t rate;
        QtEvent e;
        REQUIRE(!qt_range(w,0,&range,&rate) && !qt_event(w,0,&e));
        hash=hash*31+qw_now(w);
        hash=hash*31+range.lo;
        hash=hash*31+range.hi;
        hash=hash*31+e.hit.verdict;
        REQUIRE(!qt_sample(w,0,until,qi_point(0)));
        if (!check) cost(s,bench_ns()-before,round,i,false);
        else {
            REQUIRE(qw_now(w)==until && rate==1 && range.hi==t->gap && range.lo==-(int64_t)t->gap);
            REQUIRE(e.hit.verdict==QT_EXCLUDED && !e.tentative);
            s->work+=method ? 1 : t->gap;
        }
    }
    s->elapsed[round]=bench_ns()-begin;
    if (check) s->hash=hash;
    else REQUIRE(hash==s->hash);
    qw_free(w);
}

int main(void)
{
    puts("case,method,revisions,rounds,setup_us,elapsed_ms,mean_us,p50_us,p95_us,p99_us,max_us,"
         "work,scans,promotions,promotion_us,retained_B,cone_B,late_1ms,digest,verified");
    Trace t={0};
    const char *word_modes[]={"continuous","incremental","deferred","auto"};
    const char *affine_modes[]={"elimination","generators"};
    const char *time_modes[]={"one-tick","world","permit"};
    t.ir=fixture("tests/data/observe/chain.quad");
    for (unsigned mode=0; mode<2; mode++) {
        uint32_t x=2027;
        for (unsigned i=0; i<STEPS; i++) {
            unsigned u=i%2;
            if (i) x=((x>>1)&0x7fff7fffU)|(u<<15)|(((x^(x>>16))&1)<<31);
            t.affine[i]=(QxPacket){!i || (mode && !(i%5)) ? QX_UNKNOWN : u,
                                   mode && !(i%3) ? QX_UNKNOWN : (x>>16)&1};
        }
        compare(mode ? "chain-partial" : "chain-complete",&t,affine_modes,2,affine);
    }
    qi_free(t.ir);
    for (unsigned mode=0; mode<4; mode++) {
        const char *name[]={"ring-total","ring-point","ring-switch","single-63"};
        t.ir=fixture(mode==3 ? "tests/data/observe/alternating.quad" : "tests/data/observe/ring.quad");
        for (unsigned i=0; i<STEPS; i++) {
            QxWatch watch=mode==0 ? QX_TOTAL : mode==2 && i%16<2 ? QX_ALL : QX_POINT;
            t.word[i]=(QxRequest){.advance=true,.watch=watch,.site=(i*17)%t.ir->word->sites,
                .drive=mode==3 ? (QxDrive){0,i%2} : (QxDrive){i/24,i/17}};
        }
        compare(name[mode],&t,word_modes,4,words);
        qi_free(t.ir);
    }
    t.ir=fixture("tests/data/observe/skip.quad");
    t.gap=1;
    compare("clock-1",&t,time_modes,3,timeline);
    t.gap=32;
    compare("clock-32",&t,time_modes,3,timeline);
    qi_free(t.ir);
    return ferror(stdout) ? 1 : 0;
}
