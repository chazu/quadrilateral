#include "lab.h"
#include "../observations/watch.h"

static bool same(const char *x,const char *y)
{
    return x && y ? !strcmp(x,y):x==y;
}

static const char *read_truth(QWorld *w,unsigned i)
{
    const char *paths[]={"signal.x","signal.y","signal.z"};
    const char *values[]={NULL,"false","true","unknown"};
    uint64_t mask=qw_get_set(w,paths[i]);
    CHECK(mask && mask<4);
    return values[mask];
}

static void reject(View *v,const Frame *f)
{
    View old=*v;
    CHECK(!apply_frame(v,f));
    CHECK(v->revision==old.revision && v->time==old.time && v->enabled==old.enabled &&
          v->subscription==old.subscription);
    for (unsigned i=0;i<3;i++) CHECK(v->values[i].symbol==old.values[i].symbol);
}

typedef struct {
    Stream stream;
    View consumer;
    unsigned frames, changes, rereads, empty;
} Client;

static Frame check(Client *c,unsigned enabled,uint64_t through,bool restore)
{
    View *v=&c->consumer;
    Frame f=sample_retained(&c->stream,enabled,restore,through);
    unsigned j=0;
    for (unsigned i=0;i<3;i++) {
        const char *value=enabled&(1u<<i) ? read_truth(c->stream.world,i):NULL;
        if (same(value,v->values[i].symbol)) continue;
        CHECK(j<f.count && f.pair[j].key==i && same(f.pair[j].add.symbol,value));
        CHECK(same(f.pair[j].remove.symbol,v->values[i].symbol));
        j++;
    }
    CHECK(j==f.count);
    if (j) {
        Frame bad=f;
        bad.pair[j-1].add=(Value){.tag=SYMBOL,.symbol="not a truth"};
        reject(v,&bad);
    }
    CHECK(apply_frame(v,&f));
    reject(v,&f);
    CHECK(v->time==qw_now(c->stream.world) && v->revision==++c->frames);
    for (unsigned i=0;i<3;i++)
        CHECK(same(v->values[i].symbol,enabled&(1u<<i) ? read_truth(c->stream.world,i):NULL));
    c->changes+=j;
    c->rereads+=f.resync;
    c->empty+=!j;
    return f;
}

static uint64_t discard(QWorld *w,uint64_t cut,uint64_t previous)
{
    size_t n;
    const QwChange *log=qw_changes(w,&n);
    for (size_t i=0;i<n && log[i].epoch<cut;i++) previous=log[i].epoch;
    qw_changes_discard(w,cut);
    return previous;
}

void delivery(void)
{
    Front *front=load_source("proto/interfaces/delivery.quad",NULL);
    QIr *ir=qf_elaborate(front,NULL);
    Plan p;
    CHECK(ir && compile_plan(front,ir,&p) && p.count==3);
    QWorld *w;
    WORLD(qi_instantiate(ir,0,NULL,&w,NULL));
    WORLD(qw_run(w,0));
    Client a={0},b={0};
    CHECK(subscribe(&a.stream,&p,w));
    index_cells(&a.stream);
    CHECK(subscribe(&b.stream,&p,w));
    a.consumer=a.stream.last;
    b.consumer=b.stream.last;
    Frame first=check(&a,7,0,false);
    reject(&b.consumer,&first);
    check(&b,7,0,false);
    View lag=a.consumer;
    Frame silent=check(&a,7,0,false);
    CHECK(!silent.count);
    WORLD(qw_input_set(w,"signal.x",1));
    Frame seen=check(&a,7,0,false);
    reject(&lag,&seen);
    CHECK(apply_frame(&lag,&silent) && apply_frame(&lag,&seen));
    size_t n;
    qw_changes(w,&n);
    CHECK(n==1);
    /* The log has one different entry after compaction. A position
     * cursor of one would have missed the second change. */
    uint64_t through=discard(w,UINT64_MAX,0);
    WORLD(qw_input_set(w,"signal.x",2));
    qw_changes(w,&n);
    CHECK(n==1 && !check(&a,7,through,false).resync);
    CHECK(check(&b,7,through,false).resync);

    /* Dropping an unseen write removes the only invalidation. */
    WORLD(qw_input_set(w,"signal.x",1));
    through=discard(w,UINT64_MAX,through);
    Stream uninformed=a.stream;
    Frame stale=sample(&uninformed,false);
    CHECK(!stale.count && !same(uninformed.last.values[0].symbol,read_truth(w,0)));
    CHECK(check(&a,7,through,false).resync);

    /* The same time and the same epoch can occur on another branch. */
    void *snap;
    size_t length;
    WORLD(qw_snapshot(w,&snap,&length));
    WORLD(qw_input_set(w,"signal.x",2));
    check(&a,7,through,false);
    WORLD(qw_restore(w,snap,length));
    WORLD(qw_input_set(w,"signal.y",2));
    CHECK(qn_epoch(qw_net(w))==a.stream.epoch);
    uninformed=a.stream;
    stale=sample(&uninformed,false);
    CHECK(!stale.count && !same(uninformed.last.values[0].symbol,read_truth(w,0)));
    through=0;
    check(&a,7,through,true);
    check(&b,7,through,true);

    /* Independent readers, changing demand and trimming an arbitrary
     * number of whole epochs between staggered samples. */
    uint32_t seed=17;
    for (unsigned t=1;t<=4096;t++) {
        seed=seed*1664525u+1013904223u;
        WORLD(qw_input_set(w,(seed>>9)&1 ? "signal.x":"signal.y",1+(seed>>16)%3));
        if (t%5==0) WORLD(qw_run(w,qw_now(w)+1));
        if (t%7==0) {
            uint64_t now=qn_epoch(qw_net(w));
            through=discard(w,now+1-(seed%5),through);
        }
        check(&a,(seed>>11)&7,through,false);
        if (t%11==0) check(&b,(seed>>24)&7,through,false);
        if (t%251==0) {
            WORLD(qw_restore(w,snap,length));
            through=0;
            check(&a,7,through,true);
            check(&b,7,through,true);
        }
    }
    CHECK(a.empty && b.empty && b.rereads>16 && b.rereads<b.frames);
    printf("Delivery: fast=%u slow=%u changes=%u empty=%u rereads=%u/%u\n",
           a.frames,b.frames,a.changes+b.changes,a.empty+b.empty,a.rereads,b.rereads);
    free(snap);
    qw_free(w);
    qi_free(ir);
    qf_free(front);
}
