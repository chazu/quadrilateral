#include "lab.h"
#include <string.h>

/* A fact key is (component, predicate, participant). Pack the finite
 * universe into a bitset. The six edge positions are ordered pairs:
 * 01,02,10,12,20,21. No address or allocation index occurs in a delta. */
typedef uint32_t Facts;
enum { SEED = 6, TRUE_CELL = 9, UNKNOWN_CELL = 12, MODEL = 15, TARGET = 17,
       ALIVE = 19, CONDITION = 20, ENABLED = 22, N = 3, COMPONENTS = 2 };
#define BIT(i) (UINT32_C(1) << (i))
#define GRAPH (BIT(9)-1)
typedef struct { Facts minus, plus; } Delta;
typedef struct { Facts input, view; unsigned joins; } Component;
typedef struct {
    Component parts[COMPONENTS];
    Facts replica[COMPONENTS];
    unsigned revisions, scans, inserts, resets;
} Store;

static Facts edge(int i, int j)
{
    return i == j ? 0 : BIT(2*i + j - (j>i));
}

/* Independent fresh answer by matrix closure. Unknown means a node
 * has no positive proof, not that its negation was derived. */
static Facts fresh(Facts input)
{
    bool path[N][N];
    for (int i=0; i<N; i++) for (int j=0; j<N; j++)
        path[i][j] = i==j || (input & edge(i,j));
    for (int k=0; k<N; k++) for (int i=0; i<N; i++) for (int j=0; j<N; j++)
        path[i][j] |= path[i][k] && path[k][j];
    Facts view = input;
    for (int j=0; j<N; j++) {
        bool reached = false;
        for (int i=0; i<N; i++) reached |= (input & BIT(SEED+i)) && path[i][j];
        view |= BIT((reached ? TRUE_CELL : UNKNOWN_CELL)+j);
    }
    return view;
}

/* Joint fixed point. A proved cell emits ready(i). The positive rule
 * ready(i), edge(i,j) -> support(j) projects away i. Each new support
 * narrows a Boolean, which can enable another round of the join. */
static Facts maintain(Component *part, Facts input, Facts reusable)
{
    QNet *net = qn_new();
    REQUIRE(net);
    QnCell ready[N], seed[N], support[N];
    for (int i=0; i<N; i++) {
        NET(qn_set_cell(net,1,2,3,&ready[i]));
        NET(qn_set_cell(net,1,2,(input & BIT(SEED+i)) ? 2 : 3,&seed[i]));
        NET(qn_set_cell(net,1,2,(reusable & BIT(TRUE_CELL+i)) ? 2 : 3,&support[i]));
        NET(qn_or(net,ready[i],seed[i],support[i]));
    }
    /* On insertion the old closure already covers old tuples joined
     * with old edges. Join them only with newly inserted edges. */
    Facts emitted = (reusable >> TRUE_CELL) & (BIT(N)-1);
    Facts added = input & ~part->input;
    for (int i=0; i<N; i++) if (emitted & BIT(i))
        for (int j=0; j<N; j++) if (added & edge(i,j)) {
            part->joins++;
            NET(qn_tell_set(net,support[j],2));
        }
    for (;;) {
        NET(qn_propagate(net));
        Facts frontier = 0;
        for (int i=0; i<N; i++)
            if (qn_get_set(net,ready[i]) == 2) frontier |= BIT(i);
        frontier &= ~emitted;
        if (!frontier) break;
        emitted |= frontier;
        for (int i=0; i<N; i++) if (frontier & BIT(i))
            for (int j=0; j<N; j++) if (i != j) {
                part->joins++;
                if (input & edge(i,j)) NET(qn_tell_set(net,support[j],2));
            }
    }
    Facts result = input;
    for (int j=0; j<N; j++)
        result |= BIT(((emitted & BIT(j)) ? TRUE_CELL : UNKNOWN_CELL)+j);
    qn_free(net);
    return result;
}

/* One settled revision. On deletion, discard all recursive support in
 * the affected partition. A cycle cannot justify its own survival. */
static Delta update(Store *s, int dirty, Facts input)
{
    Component *part = &s->parts[dirty];
    int other = 1-dirty;
    unsigned untouched = s->parts[other].joins;
    Facts old = part->view;
    Facts removed = (part->input & ~input) & GRAPH;
    if (!old || ((part->input ^ input) & GRAPH)) {
        if (removed) s->resets++;
        else if (old) s->inserts++;
        part->view = maintain(part,input,removed ? 0 : old);
    } else {
        part->view = (old & ~part->input) | input;
    }
    part->input = input;
    Delta d = {old & ~part->view, part->view & ~old};
    REQUIRE(!(s->replica[dirty] & d.plus) && !(d.minus & ~s->replica[dirty]));
    s->replica[dirty] = (s->replica[dirty] & ~d.minus) | d.plus;
    s->revisions++;

    /* Global scan only in the checker. Verify the exact signed difference
     * and a consumer with no access to the incremental engine. */
    for (int c=0; c<COMPONENTS; c++) {
        if (!s->parts[c].view) continue;
        s->scans++;
        Facts expected = fresh(s->parts[c].input);
        REQUIRE(expected == s->replica[c] && expected == s->parts[c].view);
        if (c == dirty) REQUIRE((old & ~expected) == d.minus && (expected & ~old) == d.plus);
    }
    REQUIRE(untouched == s->parts[other].joins);
    return d;
}

static void exhaustive_updates(void)
{
    Store s = {0};
    update(&s,1,GRAPH);
    unsigned baseline = s.parts[1].joins;
    unsigned cases = 0;
    for (Facts g=0; g<=GRAPH; g++) {
        update(&s,0,g);
        for (int k=0; k<9; k++) {
            update(&s,0,g ^ BIT(k));
            update(&s,0,g);
            cases++;
        }
    }
    REQUIRE(s.resets && s.inserts && s.parts[1].joins == baseline);
    REQUIRE(cases == 4608);
    printf("Deltas: %u single-bit transitions plus reversals, %u join probes, %u reference partition reads, "
           "%u unrelated probes\n", cases,s.parts[0].joins,s.scans,s.parts[1].joins-baseline);
}

static QkResult noop(QkInstance *i, QkCall *call)
{
    (void)i;
    (void)call;
    return QK_OK;
}

typedef struct { QWorld *w; QwPhen owner, instance; } Fixture;

static Fixture build(void)
{
    static const QkKernel map = {
        .abi_version=QK_ABI_VERSION, .size=sizeof map, .qr_version=QR_VERSION,
        .name="research.noop", .flags=QK_MAP | QK_STATELESS, .map=noop
    };
    Fixture f = {0};
    QWorld *w = f.w = qw_new(1,-6);
    REQUIRE(w);
    QNet *n = qw_net(w);
    QwKind k;
    QnCell x, condition;
    WORLD(qw_phenomenon(w,"p",&f.owner));
    WORLD(qw_kind(w,"scalar","",0,false,&k));
    WORLD(qw_cell(w,"p.x",k,((QInterval){0,1}),&x));
    WORLD(qw_set_cell(w,"p.enabled",qw_boolean(w),3,NULL));
    for (int i=0; i<2; i++) {
        const char *name = i ? "b" : "a";
        QnCell c;
        WORLD(qw_model(w,f.owner,name));
        WORLD(qw_model_begin(w,f.owner,name));
        WORLD(qw_cell(w,i ? "p.b.value" : "p.a.value",k,qi_point(i),&c));
        NET(qn_equal(n,x,c,NULL));
        qw_model_end(w);
        WORLD(qw_port(w,f.owner,"out",name,i ? "p.b" : "p.a"));
    }
    WORLD(qw_transition(w,f.owner,"forward","a","b",&map));
    WORLD(qw_transition(w,f.owner,"back","b","a",&map));
    WORLD(qw_derived_set_cell(w,"p.condition",qw_boolean(w),3,&condition));
    NET(qn_reify_in(n,condition,x,qi_point(1)));
    WORLD(qw_instance(w,"q",&f.instance));
    WORLD(qw_run(w,0));
    qw_log_changes(w,true);
    return f;
}

/* The declared port targets here have distinct values. Check the actual
 * binding through the public port and retain its named target in the view. */
static Facts observe(Fixture f)
{
    int model = !strcmp(qw_active_model(f.w,f.owner),"b");
    QInterval port = qw_get(f.w,"p.out.value");
    int cond = (int)qw_get_set(f.w,"p.condition");
    int enabled = (int)qw_get_set(f.w,"p.enabled");
    REQUIRE(port.lo == model && port.hi == model && cond == model+1);
    REQUIRE(enabled >= 1 && enabled <= 3);
    Facts facts = edge(0,2) | edge(1,2) | edge(2,1) | BIT(MODEL+model) |
                  BIT(TARGET+model) | BIT(CONDITION+cond-1) | BIT(ENABLED+enabled-1);
    if (enabled == 2) facts |= BIT(SEED);
    if (cond == 2) facts |= BIT(SEED+1);
    if (qw_alive(f.w,f.instance)) facts |= BIT(ALIVE) | BIT(SEED+2);
    return facts;
}

typedef struct {
    Fixture fixture;
    Store store;
    size_t cursor;
    unsigned silent;
} Observer;

static void boundary(QWorld *w, void *ctx)
{
    Observer *o = ctx;
    Fixture f = o->fixture;
    REQUIRE(w == f.w && qw_now(w) == o->store.revisions);
    /* The fixture declares the only dependencies. A switch invalidates
     * the target and condition even when there are no changed bases. */
    size_t n;
    const QwChange *changes = qw_changes(w,&n);
    Facts input = o->store.parts[0].input;
    bool switched = !(input & BIT(MODEL + !strcmp(qw_active_model(w,f.owner),"b")));
    bool alive = qw_alive(w,f.instance);
    bool dirty = switched || alive != !!(input & BIT(ALIVE));
    for (; o->cursor<n; o->cursor++)
        if (!strcmp(qw_cell_path(w,changes[o->cursor].cell),"p.enabled")) dirty = true;
    if (dirty) input = observe(f);
    else o->silent++;
    REQUIRE(input == observe(f));  /* independent full read on every callback */
    Delta d = update(&o->store,0,input);
    REQUIRE((d.minus || d.plus) == dirty);
    REQUIRE(alive == (qw_now(w)%3 != 0) && !!(input & BIT(MODEL+1)) == alive);
}

static void internal_boundaries(void)
{
    Fixture f = build();
    WORLD(qw_attach(f.w,f.owner,clock_source()));
    WORLD(qw_exists_when(f.w,f.instance,"p.enabled"));
    QwCondition on = qw_when_true("enabled"), off = qw_when_false("enabled");
    WORLD(qw_transition_when(f.w,f.owner,"forward",&on));
    WORLD(qw_transition_when(f.w,f.owner,"back",&off));
    Observer o = {.fixture=f};
    update(&o.store,0,observe(f));
    qw_on_boundary(f.w,boundary,&o);
    WORLD(qw_run(f.w,6));
    REQUIRE(o.store.revisions == 7 && o.silent == 2 && qw_switches(f.w) == 4);
    printf("One run: 6 settled boundaries, 4 structural changes, 2 unchanged views\n");
    qw_free(f.w);
}

void check_deltas(void)
{
    internal_boundaries();
    exhaustive_updates();
    Fixture f = build(), copy = build();
    Store s = {0}, playback = {0};
    update(&s,0,observe(f));
    update(&playback,0,observe(copy));
    void *bytes;
    size_t len, count;
    WORLD(qw_snapshot(f.w,&bytes,&len));
    qw_record(f.w,true);

    for (int i=0; i<8; i++) {
        int64_t time = qw_now(f.w);
        switch (i) {
        case 0: WORLD(qw_switch_to(f.w,f.owner,"b")); break;
        case 1: WORLD(qw_input_set(f.w,"p.enabled",2)); break;
        case 2: WORLD(qw_start(f.w,f.instance)); break;
        case 3: WORLD(qw_run(f.w,5)); break;
        case 4: WORLD(qw_switch_to(f.w,f.owner,"a")); break;
        case 5: WORLD(qw_input_set(f.w,"p.enabled",1)); break;
        case 6: WORLD(qw_end(f.w,f.instance)); break;
        case 7: WORLD(qw_input_set(f.w,"p.enabled",3)); break;
        }
        REQUIRE(qw_now(f.w) == (i == 3 ? 5 : time));
        Delta d = update(&s,0,observe(f));
        if (i == 0) {
            qw_changes(f.w,&count);
            REQUIRE(count == 0 && (d.plus & BIT(CONDITION+1)) && (d.minus & BIT(CONDITION)));
            REQUIRE((d.plus & BIT(TARGET+1)) && (d.minus & BIT(TARGET)));
        }
        if (i == 3) REQUIRE(!d.plus && !d.minus);
        if (i == 4 || i == 5) REQUIRE(!(d.minus & BIT(TRUE_CELL+2)));
        if (i == 6) REQUIRE((d.minus & BIT(TRUE_CELL+1)) && (d.minus & BIT(TRUE_CELL+2)));
        const QwCall *calls = qw_calls(f.w,&count);
        REQUIRE(count == (size_t)i+1);
        WORLD(qw_replay(copy.w,calls+i,1));
        Delta replayed = update(&playback,0,observe(copy));
        REQUIRE(d.minus == replayed.minus && d.plus == replayed.plus);
        REQUIRE(qw_hash(f.w) == qw_hash(copy.w));
    }
    /* Restore over a different live view. Re-observe even with an empty log. */
    WORLD(qw_switch_to(f.w,f.owner,"b"));
    update(&s,0,observe(f));
    WORLD(qw_restore(f.w,bytes,len));
    free(bytes);
    Delta restored = update(&s,0,observe(f));
    REQUIRE(restored.minus & BIT(TRUE_CELL+2));
    REQUIRE(s.replica[0] == playback.replica[0] && qw_now(f.w) == 0);
    printf("World: silent base log on switch, 8 identical replay deltas, restored view at revision %u\n",s.revisions);
    qw_free(copy.w);
    qw_free(f.w);
}
