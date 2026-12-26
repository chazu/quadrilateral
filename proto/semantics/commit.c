#include "lab.h"

/* A forward-only implementation. The public relation has one interval.
 * Represent it by two ticks so an input can change strictly inside it.
 * No output is due at the intervening tick. */
struct QkInstance { const QkHost *host; int predicted; };
enum { LEFT, RIGHT, CONTROL, PHASE, TAG, EVENT };

static QkResult create(const QkKernel *k, const QkHost *host, QkCall *call, QkInstance **out)
{
    (void)k;
    (void)call;
    *out = malloc(sizeof **out);
    if (!*out) return QK_ERROR;
    **out = (QkInstance){host, -1};
    return QK_OK;
}

static void destroy(QkInstance *i) { free(i); }

static QkResult predict(QkInstance *i, QkCall *call, QkPrediction *p)
{
    QInterval u = i->host->read(call, CONTROL);
    REQUIRE(u.lo == u.hi);
    i->predicted = (int)u.lo;
    REQUIRE(i->host->assume(call, CONTROL, u) == QK_HOST_OK);
    p->horizon = p->event_lo = p->event_hi = 2;
    return QK_OK;
}

static QkResult publish(QkInstance *i, QkCall *call, int u, bool elapsed)
{
    const QkHost *h = i->host;
    int phase_bit = h->read_set(call, PHASE) == 2;
    int tag_bit = h->read_set(call, TAG) == 2;
    int64_t amount = u * (h->read(call, LEFT).lo - h->read(call, RIGHT).lo);
    REQUIRE(h->transfer(call, 0, amount) == QK_HOST_OK);
    REQUIRE(h->write_atom(call, PHASE, phase_bit ^ u) == QK_HOST_OK);
    REQUIRE(h->write_atom(call, TAG, tag_bit ^ u) == QK_HOST_OK);
    REQUIRE(h->write_atom(call, EVENT, elapsed && u && phase_bit) == QK_HOST_OK);
    return QK_OK;
}

static QkResult advance(QkInstance *i, QkCall *call, int64_t to)
{
    return to == 2 ? publish(i, call, i->predicted, true) : QK_OK;
}

static QkResult jump(QkInstance *i, QkCall *call)
{
    return publish(i, call, (int)i->host->read(call, CONTROL).lo, false);
}

static Outcome run(int s, int input, bool interrupt)
{
    const QkSlot slots[] = {
        {"x", QK_STOCK, "kg", 0, {0,2}}, {"y", QK_STOCK, "kg", 0, {0,2}},
        {"u", QK_IN, "", 0, {0,1}}, {"phase", QK_STATE, "atoms", 0, {0,1}},
        {"tag", QK_STATE, "atoms", 0, {0,1}}, {"event", QK_OUT, "atoms", 0, {0,1}}
    };
    const QkTransfer transfer = {"move", LEFT, RIGHT, true};
    bool elapsed = input & 2;
    const QkKernel k = {
        .abi_version = QK_ABI_VERSION, .size = sizeof k, .qr_version = QR_VERSION,
        .name = "research.step", .flags = elapsed ? QK_EVOLVE : QK_MAP,
        .slots = slots, .nslots = sizeof slots / sizeof *slots,
        .transfers = &transfer, .ntransfers = 1,
        .create = create, .destroy = destroy, .predict = predict, .advance = advance, .map = jump
    };
    QWorld *w = qw_new(1, 0);
    REQUIRE(w);
    QwPhen p;
    QwKind mass, scalar;
    WORLD(qw_phenomenon(w, "p", &p));
    WORLD(qw_kind(w, "mass", "kg", 0, true, &mass));
    WORLD(qw_kind(w, "scalar", "", 0, false, &scalar));
    WORLD(qw_cell(w,"p.x",mass,qi_point(s/4),NULL));
    WORLD(qw_cell(w,"p.y",mass,qi_point(2-s/4),NULL));
    WORLD(qw_cell(w,"p.u",scalar,qi_point(input%2 ^ interrupt),NULL));
    WORLD(qw_set_cell(w,"p.phase",qw_boolean(w),1u << phase(s),NULL));
    WORLD(qw_set_cell(w,"p.tag",qw_boolean(w),1u << tag(s),NULL));
    WORLD(qw_set_cell(w,"p.event",qw_boolean(w),1,NULL));
    if (elapsed) {
        WORLD(qw_attach(w,p,&k));
        if (interrupt) {
            WORLD(qw_run(w,1));
            REQUIRE(qw_predicts(w,p) == 1 && qw_get(w,"p.x").lo == s/4);
            WORLD(qw_input(w,"p.u",qi_point(input%2)));
        }
        WORLD(qw_run(w,2));
        REQUIRE(qw_predicts(w,p) == (interrupt ? 2u : 1u));
    } else {
        WORLD(qw_model(w,p,"a"));
        WORLD(qw_model(w,p,"b"));
        WORLD(qw_switch(w,p,"b",&k));
    }
    REQUIRE(qw_now(w) == (elapsed ? 2 : 0) && qw_total(w,mass) == 2);
    QInterval x = qw_get(w,"p.x"), y = qw_get(w,"p.y");
    REQUIRE(x.lo == x.hi && y.lo == y.hi && x.lo+y.lo == 2 && x.lo >= 0 && y.lo >= 0);
    int h = (int)qw_get_set(w,"p.phase"), t = (int)qw_get_set(w,"p.tag"), e = (int)qw_get_set(w,"p.event");
    REQUIRE((h == 1 || h == 2) && (t == 1 || t == 2) && (e == 1 || e == 2));
    Outcome result = {state((int)x.lo,h-1,t-1),e-1};
    qw_free(w);
    return result;
}

void check_commits(const Relation *r)
{
    int commits = 0, invalidations = 0;
    for (int s = 0; s < STATES; s++) for (int u = 0; u < INPUTS; u++) {
        Outcome allowed = r->row[s][u], got = run(s,u,false);
        REQUIRE(allowed.state == got.state && allowed.event == got.event);
        commits++;
        if (u & 2) {
            Outcome revised = run(s,u,true);
            REQUIRE(revised.state == got.state && revised.event == got.event);
            invalidations++;
        }
    }
    printf("Host: %d conserved commits, %d interrupted predictions agree with fresh runs\n", commits, invalidations);
}

/* Drive six internal boundaries in a single run, including two no-ops.
 * A stateless periodic source lets the delta experiment test observation
 * after the host has run the lifecycle and model transitions. */
static QkResult tick(QkInstance *i, QkCall *call, QkPrediction *p)
{
    p->horizon = i->host->now(call) + 1;
    return QK_OK;
}

static QkResult emit(QkInstance *i, QkCall *call, int64_t to)
{
    REQUIRE(i->host->write_atom(call,0,(to % 3) != 0) == QK_HOST_OK);
    return QK_OK;
}

const QkKernel *clock_source(void)
{
    static const QkSlot slot = {"enabled", QK_OUT, "atoms", 0, {0,1}};
    static const QkKernel k = {
        .abi_version=QK_ABI_VERSION, .size=sizeof k, .qr_version=QR_VERSION,
        .name="research.clock", .flags=QK_EVOLVE | QK_STATELESS,
        .slots=&slot, .nslots=1, .create=create, .destroy=destroy, .predict=tick, .advance=emit
    };
    return &k;
}
