#include "check.h"
#include "watch.h"

extern const QkKernel *clock_source(void);
static QkResult identity(QkInstance *i, QkCall *call)
{
    (void)i;
    (void)call;
    return QK_OK;
}

typedef struct {
    Front *front;
    Stream stream;
    View replica;
    unsigned published, side, where, which;
    int true_count;
    unsigned facts;
    unsigned reads, changes, steps, silent, rebindings;
} Client;

static unsigned find_key(const Plan *p, const char *name)
{
    for (unsigned i=0; i<p->count; i++) if (!strcmp(name,p->watch[i].key)) return i;
    exit(1);
}

/* A second consumer. No access to the world or old replica. */
static int contribution(Client *c, const Watch *w, const char *value, const char *sign)
{
    if (!value) return 0;
    Front *f=c->front;
    QfStore *out=qf_store_new();
    QfOp *op=qf_op_new(f);
    const char *fields[]={"key","channel","payload","direction"};
    const char *channels[]={"truth","model","binding"};
    const char *strings[]={w->key,channels[w->mode],value,sign};
    uint32_t ids[4];
    QfNode *values[4];
    for (int i=0; i<4; i++) {
        ids[i]=feat_lookup(f,qf_sym(f,fields[i]));
        CHECK(ids[i]!=QF_BOTTOM);
        values[i]=qf_build_text(op,out,strings[i]);
    }
    uint32_t type=type_lookup(f,qf_sym(f,"#Signed"));
    CHECK(type!=QF_BOTTOM);
    QfNode *fact=qf_build_struct(op,out,type,ids,values,4);
    uint32_t gain=qf_instance(f,"gained"), loss=qf_instance(f,"lost");
    CHECK(fact && gain!=QF_BOTTOM && loss!=QF_BOTTOM);
    bool plus=qf_unify(op,fact,f->insts.v[gain].node,out,NULL)!=NULL;
    bool minus=qf_unify(op,fact,f->insts.v[loss].node,out,NULL)!=NULL;
    CHECK(!(plus && minus));
    c->facts++;
    qf_op_free(op);
    qf_store_free(out);
    return plus-minus;
}

static const char *truth(uint64_t mask)
{
    CHECK(mask>=1 && mask<=3);
    return mask==1 ? "false" : mask==2 ? "true" : "unknown";
}

static Frame check(Client *c, bool reset)
{
    QWorld *w=c->stream.world;
    Frame d=sample(&c->stream,reset);
    View *v=&c->replica;
    Frame bad=d;
    bad.revision++;
    CHECK(!apply_frame(v,&bad));
    if (d.count) {
        bad=d;
        bad.pair[d.count-1].remove=(Value){.tag=SYMBOL,.symbol="wrong"};
        CHECK(!apply_frame(v,&bad));
    }
    CHECK(apply_frame(v,&d) && !apply_frame(v,&d));
    for (unsigned i=0; i<d.count; i++) {
        const Watch *watch=&d.plan->watch[d.pair[i].key];
        c->true_count += contribution(c,watch,d.pair[i].remove.symbol,"remove");
        c->true_count += contribution(c,watch,d.pair[i].add.symbol,"add");
    }
    /* Oracle has no log, IR dependency information or cached result. */
    QwPhen p;
    WORLD(qw_find_phenomenon(w,"source",&p));
    const char *model=qw_active_model(w,p);
    bool left=!strcmp(model,"left");
    uint64_t bit=qw_get_set(w,left ? "source.left.bit" : "source.right.bit");
    uint64_t gate=qw_get_set(w,"out.gate"), side=qw_get_set(w,"side.enabled");
    uint64_t both=gate==1 || bit==1 ? 1 : (gate==2 && bit==2 ? 2 : 3);
    CHECK(both==qw_get_set(w,"out.result") && bit==qw_get_set(w,"source.signal.bit"));
    CHECK(!strcmp(v->values[c->published].symbol,truth(both)));
    CHECK(!strcmp(v->values[c->side].symbol,truth(side==3 ? 3 : 3-side)));
    CHECK(!strcmp(v->values[c->which].symbol,model));
    CHECK(!strcmp(v->values[c->where].symbol,left ? "source.left.signal" : "source.right.signal"));
    CHECK(c->true_count==(both==2)+(side==1));
    CHECK(v->time==qw_now(w) && v->revision==++c->steps);
    c->reads+=d.reads;
    c->changes+=d.count;
    c->silent+=!d.count;
    return d;
}

static void boundary(QWorld *world, void *ctx)
{
    Client *c=ctx;
    CHECK(world==c->stream.world);
    Frame d=check(c,false);
    CHECK(d.reads<=1 && (!d.count || d.pair[0].key==c->side));
}

void observers(void)
{
    const char *file="proto/observations/views.quad";
    static const QkKernel map={
        .abi_version=QK_ABI_VERSION,.size=sizeof map,.qr_version=QR_VERSION,
        .name="check.identity",.flags=QK_MAP|QK_STATELESS,.map=identity
    };
    const QkKernel *kernels[]={&map};
    QiOptions opts={.kernels=kernels,.nkernels=1};
    Front *f=load_source(file,NULL);
    QIr *ir=qf_elaborate(f,&opts);
    if (!ir) diagnostics(f);
    CHECK(ir);
    Plan p;
    CHECK(compile_plan(f,ir,&p) && p.count==4);
    const char *invalid[]={"bad: #Truth & {path:\"absent\"}", "bad: #Truth & {path:\"source.signal\"}",
                           "bad: #Watch & {path:\"side.result\",mode:\"bad\"}", "bad: #Truth"};
    for (unsigned i=0; i<sizeof invalid/sizeof *invalid; i++) {
        Front *wrong=load_source(file,invalid[i]);
        Plan dummy;
        CHECK(!compile_plan(wrong,ir,&dummy));
        qf_free(wrong);
    }
    QWorld *w=NULL;
    WORLD(qi_instantiate(ir,1,&opts,&w,NULL));
    WORLD(qw_run(w,0));
    Client c={.front=f,.published=find_key(&p,"published"),.side=find_key(&p,"unrelated"),
              .where=find_key(&p,"where"),.which=find_key(&p,"which")};
    CHECK(subscribe(&c.stream,&p,w));
    c.replica=c.stream.last;
    CHECK(check(&c,false).count==4);
    void *snapshot;
    size_t len;
    WORLD(qw_snapshot(w,&snapshot,&len));
    QwPhen source, side;
    WORLD(qw_find_phenomenon(w,"source",&source));
    WORLD(qw_find_phenomenon(w,"side",&side));

    const char *input[]={"source.left.bit","source.right.bit","out.gate","side.enabled"};
    for (int code=0; code<81; code++) {
        for (int i=0, n=code; i<4; i++, n/=3) {
            WORLD(qw_input_set(w,input[i],1+n%3));
            Frame d=check(&c,false);
            CHECK(d.reads<=1 && (!d.count || d.pair[0].key==(i==3 ? c.side : c.published)));
        }
        for (int right=1; right>=0; right--) {
            size_t before, after;
            qw_changes(w,&before);
            WORLD(qw_switch_to(w,source,right ? "right" : "left"));
            qw_changes(w,&after);
            CHECK(before==after);
            Frame d=check(&c,false);
            CHECK(d.reads==3 && (d.count==2 || d.count==3));
            c.rebindings+=d.count==2;
        }
    }
    CHECK(c.rebindings && c.rebindings<162);
    WORLD(qw_input_set(w,"side.enabled",1));
    check(&c,false);
    WORLD(qw_run(w,1));
    check(&c,false);
    WORLD(qw_restore(w,snapshot,len));
    Frame restored=check(&c,true);
    CHECK(restored.resync && restored.reads==4 && qw_now(w)==0);
    free(snapshot);
    /* This additional driver only writes bases via the logged world API. */
    WORLD(qw_attach(w,side,clock_source()));
    qw_on_boundary(w,boundary,&c);
    unsigned old_steps=c.steps;
    WORLD(qw_run(w,6));
    CHECK(c.steps==old_steps+6);
    printf("Observations: %u revisions, %u value reads vs %u full, %u changed keys, "
           "%u empty frames, %u rebindings with identical truth\n",
           c.steps,c.reads,4*c.steps,c.changes,c.silent,c.rebindings);
    printf("Typed consumer: %u signed facts, count matches full observation at every revision\n",c.facts);
    check_commands(&p,&opts,c.published);
    qw_free(w);
    qi_free(ir);
    qf_free(f);
}
