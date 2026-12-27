#include "lab.h"
#include "../observations/watch.h"

static QkResult identity(QkInstance *instance,QkCall *call)
{
    (void)instance;
    (void)call;
    return QK_OK;
}

enum { ALIAS, COARSE, FULL, LINK, LIVE, MARK, OTHER, WHERE, WHICH, WIDE, KEYS, ALL=(1<<KEYS)-1 };
static const char *keys[]={"alias","coarse","full","link","live","mark","other","where","which","wide"};

typedef struct {
    Stream stream;
    View replica;
    QInterval level[2],other;
    unsigned mark[2],active;
    unsigned reads, changes, decimal_only, fixed_only, full_reads;
} Trial;

static bool matches(Value a,Value b)
{
    if (a.tag!=b.tag) return false;
    if (a.tag==SYMBOL) return !strcmp(a.symbol,b.symbol);
    if (a.tag==FIXED_INTERVAL) return a.fixed.lo==b.fixed.lo && a.fixed.hi==b.fixed.hi;
    if (a.tag==DECIMAL_INTERVAL) return qd_iv_eq(a.decimal,b.decimal);
    return a.tag==ABSENT;
}

/* Direct arithmetic for the bounded input sweep. Division by four
 * always fits exactly in two decimal places for these inputs. */
static Value reference(const Trial *t,unsigned key)
{
    unsigned m=t->active;
    QInterval v=t->level[m];
    const char *truth[]={NULL,"false","true","unknown"};
    switch (key) {
    case ALIAS: return (Value){.tag=SYMBOL,.symbol=truth[t->mark[0]]};
    case COARSE: return (Value){.tag=FIXED_INTERVAL,.fixed={v.lo/4-(v.lo%4<0),v.hi/4+(v.hi%4>0)}};
    case FULL: return (Value){.tag=DECIMAL_INTERVAL,.decimal={qd_make(v.lo*25,-2,0),qd_make(v.hi*25,-2,0)}};
    case LINK: case LIVE: return (Value){.tag=FIXED_INTERVAL,.fixed=v};
    case MARK: return (Value){.tag=SYMBOL,.symbol=truth[t->mark[m]]};
    case OTHER: return (Value){.tag=FIXED_INTERVAL,.fixed=t->other};
    case WIDE: {
        if (t->other.lo==Q_NINF) return (Value){.tag=DECIMAL_INTERVAL,.decimal=qd_top()};
        int64_t x=t->other.lo;
        CHECK(t->other.hi==x && x>=1000000000000000000LL);
        return (Value){.tag=DECIMAL_INTERVAL,.decimal={qd_make(x/10,1,0),qd_make((x+9)/10,1,0)}};
    }
    case WHERE: return (Value){.tag=SYMBOL,.symbol=m ? "source.second.output":"source.first.output"};
    case WHICH: return (Value){.tag=SYMBOL,.symbol=m ? "second":"first"};
    }
    CHECK(0);
    return (Value){0};
}

static unsigned check(Trial *t,unsigned enabled)
{
    Frame f=sample_selected(&t->stream,enabled,false);
    unsigned changed=0, j=0;
    for (unsigned i=0;i<KEYS;i++) {
        Value before=t->replica.values[i], after={0};
        if (enabled&(1u<<i)) {
            after=reference(t,i);
            t->full_reads++;
        }
        if (matches(before,after)) continue;
        changed|=1u<<i;
        CHECK(j<f.count && f.pair[j].key==i);
        CHECK(matches(f.pair[j].remove,before) && matches(f.pair[j].add,after));
        if (after.tag==DECIMAL_INTERVAL || after.tag==FIXED_INTERVAL) {
            Frame bad=f;
            bad.pair[j].add=(Value){.tag=SYMBOL,.symbol="true"};
            CHECK(!apply_frame(&t->replica,&bad));
            bad.pair[j].add=(Value){.tag=FIXED_INTERVAL,.fixed={1,0}};
            CHECK(!apply_frame(&t->replica,&bad));
        }
        j++;
    }
    CHECK(j==f.count);
    if ((t->replica.enabled&enabled&(1u<<FULL)) && (t->replica.enabled&enabled&(1u<<COARSE)))
        t->decimal_only+=!!(changed&(1u<<FULL)) && !(changed&(1u<<COARSE));
    if ((t->replica.enabled&enabled&(1u<<OTHER)) && (t->replica.enabled&enabled&(1u<<WIDE)))
        t->fixed_only+=!!(changed&(1u<<OTHER)) && !(changed&(1u<<WIDE));
    CHECK(apply_frame(&t->replica,&f));
    for (unsigned i=0;i<KEYS;i++)
        CHECK(matches(t->replica.values[i],enabled&(1u<<i) ? reference(t,i):(Value){0}));
    t->reads+=f.reads;
    t->changes+=j;
    return changed;
}

static void set_level(Trial *t,unsigned m,int lo,int hi)
{
    t->level[m]=(QInterval){lo,hi};
    WORLD(qw_input(t->stream.world,m ? "source.second.value":"source.first.value",t->level[m]));
}

static void toggle(Trial *t)
{
    size_t before, after;
    QWorld *w=t->stream.world;
    QwPhen p;
    WORLD(qw_find_phenomenon(w,"source",&p));
    qw_changes(w,&before);
    t->active^=1;
    WORLD(qw_switch_to(w,p,t->active ? "second":"first"));
    qw_changes(w,&after);
    CHECK(before==after);
}

void measure(void)
{
    const char *file="proto/interfaces/measure.quad";
    static const QkKernel map={
        .abi_version=QK_ABI_VERSION,.size=sizeof map,.qr_version=QR_VERSION,
        .name="test.copy",.flags=QK_MAP|QK_STATELESS,.map=identity
    };
    const QkKernel *kernels[]={&map};
    QiOptions opt={.kernels=kernels,.nkernels=1};
    Front *front=load_source(file,NULL);
    QIr *ir=qf_elaborate(front,&opt);
    if (!ir) diagnostics(front);
    CHECK(ir);
    Plan p;
    CHECK(compile_plan(front,ir,&p) && p.count==KEYS);
    for (unsigned i=0;i<KEYS;i++) CHECK(!strcmp(keys[i],p.watch[i].key));
    const char *bad[]={
        ("#Conditional: #Quanta & {a:%count,b:%count,test:.a <= .b}\n"
        "bad: #Conditional & {path:\"scale.small\",a:2,b:1}"),
        "bad: #Watch & {mode:\"quanta\",path:\"scale.small\"}",
        "bad: #Mark & {path:\"source.output.level\"}",
        "bad: #Quanta & {path:\"scale.input.mark\"}",
        "bad: #Quanta & {path:\"source.output.missing\"}",
        "#Wrong: #Watch & {kind:\"%time\"}\nbad: #Wrong & {mode:\"decimal\",path:\"scale.small\"}"
    };
    for (unsigned i=0;i<sizeof bad/sizeof *bad;i++) {
        Front *wrong=load_source(file,bad[i]);
        Plan dummy;
        CHECK(!compile_plan(wrong,ir,&dummy));
        qf_free(wrong);
    }
    QWorld *w;
    WORLD(qi_instantiate(ir,1,&opt,&w,NULL));
    WORLD(qw_run(w,0));
    Trial t={.other=qi_top(),.mark={3,3}};
    CHECK(subscribe(&t.stream,&p,w));
    index_cells(&t.stream);
    t.replica=t.stream.last;
    set_level(&t,0,1,1);
    set_level(&t,1,2,2);
    CHECK(check(&t,ALL)==ALL);
    toggle(&t);
    unsigned bits=check(&t,ALL);
    CHECK(bits==((1u<<LINK)|(1u<<LIVE)|(1u<<FULL)|(1u<<WHERE)|(1u<<WHICH)));
    for (int lo=-8;lo<=8;lo++) for (int hi=lo;hi<=8;hi++)
        for (unsigned m=0;m<2;m++) for (unsigned flag=1;flag<=3;flag++) {
            set_level(&t,m,lo,hi);
            t.mark[m]=flag;
            WORLD(qw_input_set(w,m ? "source.second.enabled":"source.first.enabled",flag));
            check(&t,ALL);
            toggle(&t);
            check(&t,ALL);
        }
    for (unsigned v=1;v<=100;v++) {
        t.other=qi_point(1000000000000000000LL+v);
        WORLD(qw_input(w,"side.value",t.other));
        unsigned keys_changed=check(&t,ALL);
        if (v==2) CHECK(keys_changed==(1u<<OTHER));
    }
    for (unsigned mask=0;mask<=ALL;mask++) {
        t.other=qi_point(1000000000000000000LL+mask);
        WORLD(qw_input(w,"side.value",t.other));
        check(&t,mask);
        toggle(&t);
        check(&t,ALL^mask);
    }
    CHECK(t.reads<t.full_reads && t.decimal_only==334 && t.fixed_only==80);
    printf("Measure storage: view=%zu bytes frame=%zu bytes\n",sizeof(View),sizeof(Frame));
    printf("Measures: revisions=%llu changes=%u reads=%u/%u decimal-only=%u fixed-only=%u\n",
           (unsigned long long)t.replica.revision,t.changes,t.reads,t.full_reads,t.decimal_only,t.fixed_only);
    qw_free(w);
    qi_free(ir);
    qf_free(front);
}
