#include "lab.h"
#include "../observations/watch.h"

struct QkInstance { const QkHost *host; };

static QkResult create(const QkKernel *self,const QkHost *host,QkCall *call,QkInstance **out)
{
    (void)self;
    (void)call;
    *out=malloc(sizeof **out);
    CHECK(*out);
    (*out)->host=host;
    return QK_OK;
}

static void destroy(QkInstance *i) { free(i); }

/* Both slots have role IN. The narrowing callback can still constrain
 * either one, without changing that slot's base. */
static void order(QkInstance *i,QkCall *call)
{
    const QkHost *h=i->host;
    QInterval x=h->read(call,0),y=h->read(call,1);
    CHECK(h->tell(call,0,(QInterval){Q_NINF,y.hi})==QK_HOST_OK);
    CHECK(h->tell(call,1,(QInterval){x.lo,Q_INF})==QK_HOST_OK);
}

static const QkSlot bounds[]={
    {"low",QK_IN,"",0,{Q_NINF,Q_INF}}, {"high",QK_IN,"",0,{Q_NINF,Q_INF}}
};
static const QkKernel narrow={
    .abi_version=QK_ABI_VERSION,.size=sizeof narrow,.qr_version=QR_VERSION,
    .name="trial.order",.flags=QK_NARROW|QK_STATELESS,.slots=bounds,.nslots=2,
    .create=create,.destroy=destroy,.narrow=order
};

static const QkSlot slots[]={
    {"input",QK_IN,"",0,{Q_NINF,Q_INF}}, {"output",QK_OUT,"",0,{Q_NINF,Q_INF}}
};
static const char *const laws[]={"same"};

static void exact(const QkTable *t)
{
    for (unsigned i=0;i<t->n;i++) t->out[1][i]=t->in[0][i];
}

static void widen(const QkTable *t)
{
    QDecIv epsilon=qd_of_fixed((QInterval){-1,1},0);
    for (unsigned i=0;i<t->n;i++) t->out[1][i]=qd_add(t->in[0][i],epsilon);
}

/* Two deliberately invalid implementations for the controls. */
static void endpoint(const QkTable *t)
{
    for (unsigned i=0;i<t->n;i++) {
        QDecIv v=t->in[0][i];
        t->out[1][i]=qd_is_inf(v.hi) ? v:qd_point(v.hi);
    }
}

static void outside(const QkTable *t)
{
    for (unsigned i=0;i<t->n;i++) t->out[1][i]=qd_point(qd_make(999,0,0));
}

static unsigned positive(QInterval v) { return v.lo>0 ? 2:v.hi<=0 ? 1:3; }

static void operation(void (*fn)(const QkTable *),const char *name)
{
    const QkOperation op={.name="relay",.slots=slots,.nslots=2,.laws=laws,.nlaws=1,.rates=fn};
    const QkKernel kernel={
        .abi_version=QK_ABI_VERSION,.size=sizeof kernel,.qr_version=QR_VERSION,
        .name="trial",.flags=QK_RATES|QK_STATELESS,.ops=&op,.nops=1
    };
    const QkKernel *kernels[]={&kernel,&narrow};
    QiOptions opt={.kernels=kernels,.nkernels=2};
    Front *f=load_source("proto/interfaces/operations.quad",NULL);
    QIr *ir=qf_elaborate(f,&opt);
    if (!ir) diagnostics(f);
    CHECK(ir && ir->nops==1 && ir->nkernels==1);
    if (ir->ops[0].why) fprintf(stderr,"Uncovered: %s\n",ir->ops[0].why);
    CHECK(!ir->ops[0].why);
    Plan p;
    CHECK(compile_plan(f,ir,&p) && p.count==3);
    CHECK(p.watch[0].refresh && !p.watch[1].refresh && p.watch[2].refresh);
    enum { LAWS, CHECKED, DIRECT, MODES };
    QWorld *w[MODES];
    Stream s[MODES];
    View v[MODES];
    for (unsigned m=0;m<MODES;m++) {
        opt.laws_only=m==LAWS;
        opt.check_operations=m==CHECKED;
        WORLD(qi_instantiate(ir,1,&opt,&w[m],NULL));
        WORLD(qw_run(w[m],0));
        CHECK(subscribe(&s[m],&p,w[m]));
        v[m]=s[m].last;
        Frame first=sample(&s[m],false);
        CHECK(apply_frame(&v[m],&first));
    }
    /* Omit the kernel invalidation in a copy of the observer. */
    Plan unsafe=p;
    unsafe.watch[0].refresh=false;
    Stream naive;
    CHECK(subscribe(&naive,&unsafe,w[DIRECT]));
    sample(&naive,false);
    WORLD(qw_input(w[DIRECT],"order.low",qi_point(7)));
    Frame stale=sample(&naive,false);
    CHECK(!stale.count && naive.last.values[0].fixed.lo==Q_NINF);
    CHECK(qw_get(w[DIRECT],"order.high").lo==7);
    unsigned lost=0, changed=0, thresholds=0, cases=0, accepted=0;
    for (int lo=-4;lo<=4;lo++) for (int hi=lo;hi<=4;hi++) {
        QInterval in={lo,hi};
        for (unsigned m=0;m<MODES;m++) {
            WORLD(qw_input(w[m],"order.low",qi_point(lo)));
            QwStatus status=qw_input(w[m],"relay.raw",in);
            if (fn==outside && m==CHECKED) {
                CHECK(status==QW_EKERNEL && strstr(qw_error(w[m]),"does not agree"));
                goto done;
            }
            WORLD(status);
            Frame frame=sample(&s[m],false);
            CHECK(frame.reads==2 && apply_frame(&v[m],&frame));
            CHECK(v[m].values[0].fixed.lo==lo && v[m].values[0].fixed.hi==Q_INF);
            QInterval current=qw_get(w[m],"relay.output");
            CHECK(current.lo==v[m].values[2].fixed.lo && current.hi==v[m].values[2].fixed.hi);
            if (m!=DIRECT) CHECK(current.lo==lo && current.hi==hi);
        }
        QInterval got=v[DIRECT].values[2].fixed;
        lost+=!qi_subset(in,got);
        changed+=in.lo!=got.lo || in.hi!=got.hi;
        thresholds+=positive(in)!=positive(got);
        bool use=qi_subset(in,got) && positive(in)==positive(got);
        accepted+=use;
        CHECK(positive(use ? got:in)==positive(in));
        cases++;
    }
    CHECK(cases==45 && fn!=outside);
    if (fn==exact) CHECK(!lost && !changed && !thresholds && accepted==45);
    if (fn==widen) CHECK(!lost && changed==cases && thresholds==9 && accepted==36);
    if (fn==endpoint) CHECK(lost==36 && changed==36 && thresholds==20 && accepted==9);
done:
    if (fn==outside) puts("Operations disjoint: QW_EKERNEL on the first finite input");
    else printf("Operations %s: checked=%u undercovered=%u changed intervals=%u "
                "changed predicates=%u safe for predicate=%u\n",
                name,cases,lost,changed,thresholds,accepted);
    for (unsigned m=0;m<MODES;m++) qw_free(w[m]);
    qi_free(ir);
    qf_free(f);
}

void operations(void)
{
    operation(exact,"identity");
    operation(widen,"widen");
    operation(endpoint,"endpoint");
    operation(outside,"disjoint");
}
