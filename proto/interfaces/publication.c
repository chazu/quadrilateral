#include "lab.h"
#include "../observations/watch.h"

struct QkInstance { const QkHost *host; };

static QkResult open_clock(const QkKernel *k,const QkHost *h,QkCall *c,QkInstance **out)
{
    (void)k;
    (void)c;
    *out=malloc(sizeof **out);
    CHECK(*out);
    (*out)->host=h;
    return QK_OK;
}

static void close_clock(QkInstance *i) { free(i); }

static QkResult predict(QkInstance *i,QkCall *c,QkPrediction *p)
{
    p->horizon=p->event_lo=p->event_hi=i->host->now(c)+1;
    return QK_OK;
}

static QkResult tick(QkInstance *i,QkCall *c,int64_t to)
{
    CHECK(i->host->write(c,0,to)==QK_HOST_OK);
    CHECK(i->host->write_atom(c,1,to%2)==QK_HOST_OK);
    return QK_OK;
}

enum { LENGTH=8 };
typedef struct {
    Stream staged;
    Frame frames[LENGTH];
    unsigned count;
} Batch;

static void collect(QWorld *w,void *ctx)
{
    Batch *b=ctx;
    CHECK(b->staged.world==w && b->count<LENGTH);
    b->frames[b->count++]=sample(&b->staged,false);
}

/* Simulate a consumer that has only the signed facts. No callback
 * publishes anything before the application call returns. */
static void commit(const Batch *b,View *replica)
{
    View next=*replica;
    for (unsigned j=0;j<b->count;j++) {
        const Frame *f=&b->frames[j];
        CHECK(apply_frame(&next,f));
        CHECK(next.time==(int64_t)j+1);
        bool alive=next.time%2;
        CHECK(!strcmp(next.values[0].symbol,alive ? "true":"false"));
        CHECK(next.enabled==(alive ? 3u:1u));
        CHECK(f->count==2 && f->pair[1].key==1);
        Value fact=alive ? f->pair[1].add:f->pair[1].remove;
        CHECK(fact.tag==FIXED_INTERVAL && qi_is_point(fact.fixed));
        CHECK(fact.fixed.lo==(alive ? next.time:next.time-1));
        CHECK((next.values[1].tag!=ABSENT)==alive);
    }
    *replica=next;
}

static void trial(const Plan *p,const QiOptions *opt,unsigned good)
{
    QWorld *w;
    WORLD(qi_instantiate(p->ir,13,opt,&w,NULL));
    Stream stream;
    CHECK(!subscribe(&stream,p,w));
    QwPhen instance;
    WORLD(qw_instance(w,"sample",&instance));
    WORLD(qw_exists_when(w,instance,"series.active"));
    WORLD(qw_run(w,0));
    WORLD(qw_input(w,"series.limit",qi_point(good)));
    CHECK(subscribe(&stream,p,w));
    View replica=stream.last;
    Frame initial=sample(&stream,false);
    CHECK(apply_frame(&replica,&initial) && replica.enabled==1);
    uint64_t before=qw_hash(w);
    void *snap;
    size_t length;
    WORLD(qw_snapshot(w,&snap,&length));
    qw_record(w,true);
    Batch stage={.staged=stream};
    qw_on_boundary(w,collect,&stage);
    CHECK(qw_run(w,LENGTH)==QW_ECONTRADICTION);
    CHECK(stage.count==good && qw_now(w)==(int64_t)good+1);
    CHECK(qw_hash(w)!=before && replica.revision==1 && stream.last.revision==1);
    size_t n;
    qw_calls(w,&n);
    CHECK(!n);
    const QwChange *changes=qw_changes(w,&n);
    CHECK(n && changes[n-1].epoch==qn_epoch(qw_net(w)));

    /* Roll back the world, discard staged views and correct the input. */
    WORLD(qw_restore(w,snap,length));
    free(snap);
    CHECK(qw_hash(w)==before && qw_now(w)==0 && !qw_alive(w,instance));
    qw_changes(w,&n);
    CHECK(!n);
    WORLD(qw_input(w,"series.limit",qi_point(LENGTH)));
    Frame reset=sample(&stream,true);
    CHECK(!reset.count && apply_frame(&replica,&reset));
    Stream endpoint;
    CHECK(subscribe(&endpoint,p,w));
    sample(&endpoint,false);
    stage=(Batch){.staged=stream};
    WORLD(qw_run(w,LENGTH));
    CHECK(stage.count==LENGTH);
    commit(&stage,&replica);
    stream=stage.staged;
    CHECK(stream.last.revision==replica.revision);
    CHECK(qw_starts(w)==LENGTH/2 && qw_ends(w)==LENGTH/2);
    CHECK(replica.time==LENGTH && replica.revision==LENGTH+2);
    CHECK(replica.enabled==1 && !strcmp(replica.values[0].symbol,"false"));
    /* An endpoint-only reader sees no changes at all. */
    Frame end=sample(&endpoint,false);
    CHECK(!end.count && end.time==LENGTH);
    const QwCall *calls=qw_calls(w,&n);
    CHECK(n==2);

    QWorld *copy;
    WORLD(qi_instantiate(p->ir,13,opt,&copy,NULL));
    WORLD(qw_instance(copy,"sample",&instance));
    WORLD(qw_exists_when(copy,instance,"series.active"));
    WORLD(qw_run(copy,0));
    WORLD(qw_input(copy,"series.limit",qi_point(good)));
    Batch replay={0};
    CHECK(subscribe(&replay.staged,p,copy));
    sample(&replay.staged,false);
    View replayed=replay.staged.last;
    qw_on_boundary(copy,collect,&replay);
    WORLD(qw_replay(copy,calls,n));
    CHECK(replay.count==stage.count);
    commit(&replay,&replayed);
    CHECK(replayed.enabled==replica.enabled && replayed.time==replica.time);
    CHECK(qw_hash(w)==qw_hash(copy));
    qw_free(copy);
    qw_free(w);
}

void publication(void)
{
    static const QkSlot slots[]={
        {"index",QK_STATE,"",0,{Q_NINF,Q_INF}}, {"active",QK_STATE,"atoms",0,{0,1}}
    };
    static const QkKernel kernel={
        .abi_version=QK_ABI_VERSION,.size=sizeof kernel,.qr_version=QR_VERSION,
        .name="trial.tick",.flags=QK_EVOLVE|QK_STATELESS,.slots=slots,.nslots=2,
        .create=open_clock,.destroy=close_clock,.predict=predict,.advance=tick
    };
    const QkKernel *kernels[]={&kernel};
    QiOptions opts={.kernels=kernels,.nkernels=1};
    Front *front=load_source("proto/interfaces/publication.quad",NULL);
    QIr *ir=qf_elaborate(front,&opts);
    if (!ir) diagnostics(front);
    Plan p;
    CHECK(ir && compile_plan(front,ir,&p) && p.count==2);
    for (unsigned i=0;i<LENGTH;i++) trial(&p,&opts,i);
    printf("Publication: %u failed calls, %u private frames discarded, %u boundaries replayed\n",
           LENGTH,LENGTH*(LENGTH-1)/2,LENGTH*LENGTH);
    qi_free(ir);
    qf_free(front);
}
