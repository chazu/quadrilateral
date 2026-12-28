#include "test.h"
#include "quad/world.h"
#include "quad/observe.h"
#include <string.h>
#include <stdlib.h>

static QWorld *pair(uint64_t seed, bool equal)
{
    QWorld *w = qw_new(seed, 0);
    QwPhen id;
    QnCell a, b;
    CHECK(w && qw_phenomenon(w, "pair", &id) == QW_OK);
    CHECK(qw_set_cell(w, "pair.a", qw_boolean(w), 3, &a) == QW_OK);
    CHECK(qw_set_cell(w, "pair.b", qw_boolean(w), 3, &b) == QW_OK);
    if (equal) CHECK(qn_set_equal(qw_net(w), a, b) == QN_OK);
    return w;
}

static void count_boundary(QWorld *w, void *arg)
{
    CHECK(qw_now(w) > 0);
    (*(unsigned *)arg)++;
}

void test_batch_publish(void)
{
    QWorld *w = pair(3, true);
    qw_log_changes(w, true);
    qw_record(w, true);
    CHECK(qw_run(w, 0) == QW_OK);
    CHECK(qw_input_set(w, "pair.a", 1) == QW_OK);
    unsigned sent = 0;
    qw_on_boundary(w, count_boundary, &sent);
    QwCall c[34] = { 0 };
    QWorld *before = w;
    uint64_t h = qw_hash(w), epoch = qn_epoch(qw_net(w));
    size_t nl, nc, pos;
    const QwChange *log = qw_changes(w, &nl);
    const QwCall *calls = qw_calls(w, &nc);
    CHECK(nl == 1 && nc == 2);
    for (size_t n = 1; n <= 32; n++) {
        c[n-1] = (QwCall){ .kind=QW_CALL_RUN, .time=(int64_t)n };
        c[n] = (QwCall){ .kind=QW_CALL_INPUT_SET, .target="pair.b", .mask=2, .time=(int64_t)n };
        CHECK(qw_batch(&w, pair(3, true), c, n+1, &pos) == QW_ECONTRADICTION && pos == n);
        CHECK(w == before && qw_hash(w) == h && qw_now(w) == 0 && qn_epoch(qw_net(w)) == epoch);
        CHECK(qw_changes(w, &nl) == log && nl == 1 && qw_calls(w, &nc) == calls && nc == 2);
        CHECK(!sent && qn_base_set(qw_net(w), 1) == 3 && qw_get_set(w, "pair.b") == 1);
    }
    CHECK(qw_batch(&w, pair(3, false), c, 1, NULL) == QW_ESNAPSHOT);
    CHECK(qw_batch(&w, pair(4, true), c, 1, NULL) == QW_ESNAPSHOT);
    c[32].mask = 1;
    CHECK(qw_batch(&w, pair(3, true), c, 33, &pos) == QW_OK);
    CHECK(pos == 33 && sent == 1 && qw_now(w) == 32);
    calls = qw_calls(w, &nc);
    log = qw_changes(w, &nl);
    CHECK(nc == 35 && nl == 2 && log[0].cell == 0 && log[1].cell == 1);
    QWorld *ref = pair(3, true);
    CHECK(qw_replay(ref, calls, nc) == QW_OK && qw_hash(ref) == qw_hash(w));
    CHECK(qw_run(w, 33) == QW_OK && sent == 2);
    CHECK(qw_batch(&w, pair(3, true), NULL, 0, NULL) == QW_OK && sent == 2);
    qw_free(w);
    qw_free(ref);
}

/* The test kernel has a private recurrence and consumes an event-indexed
 * random stream. Either missing state changes the next public result. */
struct QkInstance {
    const QkHost *host;
    uint64_t state;
};

static int fault;
static unsigned executed;

static QkResult open_counter(const QkKernel *k, const QkHost *host, QkCall *call, QkInstance **out)
{
    (void)k;
    (void)call;
    *out = calloc(1, sizeof **out);
    if (!*out) return QK_ERROR;
    (*out)->host = host;
    return QK_OK;
}

static void close_counter(QkInstance *inst) { free(inst); }

static QkResult predict_counter(QkInstance *inst, QkCall *call, QkPrediction *out)
{
    int64_t next = inst->host->now(call) + 2;
    *out = (QkPrediction){next, next, next};
    QInterval drive = inst->host->read(call, 0);
    return inst->host->assume(call, 0, drive) ? QK_ERROR : QK_OK;
}

static QkResult step_counter(QkInstance *inst, QkCall *call, int64_t to)
{
    executed++;
    QRCursor draw = inst->host->random(call, "step");
    inst->state = inst->state * 101 + qr_next(&draw) + to;
    if (fault == 3) return QK_ERROR;
    return inst->host->write(call, 1, (int64_t)(inst->state >> 8)) ? QK_ERROR : QK_OK;
}

static size_t save_counter(QkInstance *i, void *dst, size_t size)
{
    if (dst && size == sizeof i->state) {
        if (fault == 1) return 0;
        memcpy(dst, &i->state, size);
    }
    return sizeof i->state;
}

static QkResult restore_counter(QkInstance *i, const void *src, size_t size)
{
    if (fault == 2 || size != sizeof i->state) return QK_ERROR;
    memcpy(&i->state, src, size);
    return QK_OK;
}

static QWorld *counter(const QkKernel *k)
{
    QWorld *w = qw_new(4711, 0);
    QwKind kind;
    QwPhen id;
    CHECK(qw_kind(w, "count", "", 0, false, &kind) == QW_OK);
    CHECK(qw_phenomenon(w, "counter", &id) == QW_OK);
    CHECK(qw_cell(w, "counter.input", kind, qi_point(1), NULL) == QW_OK);
    CHECK(qw_cell(w, "counter.output", kind, qi_point(0), NULL) == QW_OK);
    CHECK(qw_attach(w, id, k) == QW_OK);
    return w;
}

void test_batch_kernel(void)
{
    static const QkSlot slots[] = {
        {"input", QK_IN, "", 0, {Q_NINF, Q_INF}},
        {"output", QK_STATE, "", 0, {Q_NINF, Q_INF}}
    };
    QkKernel k = {
        .abi_version=QK_ABI_VERSION, .size=sizeof k, .qr_version=QR_VERSION,
        .flags=QK_EVOLVE | QK_ISOLATED, .name="counter", .slots=slots, .nslots=2,
        .create=open_counter, .destroy=close_counter, .predict=predict_counter, .advance=step_counter,
        .save=save_counter, .restore=restore_counter
    };
    QWorld *w = counter(&k), *ref = counter(&k);
    CHECK(qw_run(w, 5) == QW_OK && qw_run(ref, 5) == QW_OK);
    uint64_t digest = qw_hash(w);
    unsigned sent = 0;
    qw_on_boundary(w, count_boundary, &sent);
    QwCall cmd[] = {
        {.kind=QW_CALL_RUN, .time=7},
        {.kind=QW_CALL_INPUT, .time=7, .target="counter.input", .value={2,2}},
        {.kind=QW_CALL_RUN, .time=11}
    };
    for (int mode = 0; mode < 3; mode++) {
        QkKernel unsupported = k;
        if (!mode) unsupported.flags &= ~QK_ISOLATED;
        if (mode == 1) unsupported.save = NULL;
        if (mode == 2) unsupported.restore = NULL;
        unsigned n = executed;
        CHECK(qw_batch(&w, counter(&unsupported), cmd, 3, NULL) == QW_EKERNEL);
        CHECK(n == executed && !sent && qw_hash(w) == digest);
    }
    for (fault = 1; fault <= 3; fault++) {
        size_t failed;
        CHECK(qw_batch(&w, counter(&k), cmd, 3, &failed) == QW_EKERNEL);
        CHECK(failed == (fault == 3 ? 0 : 3));
        CHECK(!sent && qw_now(w) == 5 && qw_hash(w) == digest);
    }
    fault = 0;
    CHECK(qw_batch(&w, counter(&k), cmd, 3, NULL) == QW_OK);
    CHECK(sent == 1 && qw_replay(ref, cmd, 3) == QW_OK);
    for (int t = 11; t < 41; t += 3) {
        CHECK(qw_hash(w) == qw_hash(ref));
        CHECK(qw_predicts(w, 0) == qw_predicts(ref, 0));
        CHECK(qw_get(w, "counter.output").lo == qw_get(ref, "counter.output").lo);
        CHECK(qw_run(w, t) == QW_OK && qw_run(ref, t) == QW_OK);
    }
    qw_free(w);
    qw_free(ref);
}

void test_kernel_forecast(void)
{
    static const QkSlot slots[] = {
        {"input", QK_IN, "", 0, {Q_NINF, Q_INF}},
        {"output", QK_STATE, "", 0, {Q_NINF, Q_INF}}
    };
    const QkKernel k = {
        .abi_version=QK_ABI_VERSION, .size=sizeof k, .qr_version=QR_VERSION,
        .flags=QK_EVOLVE | QK_ISOLATED, .name="counter", .slots=slots, .nslots=2,
        .create=open_counter, .destroy=close_counter, .predict=predict_counter, .advance=step_counter,
        .save=save_counter, .restore=restore_counter
    };
    QWorld *w=counter(&k);
    CHECK(!qw_run(w,0));
    uint64_t h=qw_hash(w);
    QwForecast first,second;
    CHECK(!qw_preview(w,0,false) && !qw_forecast(w,0,&first));
    QtLimit limit;
    CHECK(!qt_limit(w,10,&limit) && limit.reason==QT_KERNEL_EVENT && limit.producer==0 && limit.time==2);
    CHECK(first.issued==0 && first.window.horizon==2 && first.window.event_lo==2 && first.assumptions==1);
    QwAssumption a;
    CHECK(!qw_assumption(w,&first,0,&a) && a.explicit_range && a.range.lo==1 && a.range.hi==1);
    CHECK(!qw_preview(w,0,true) && !qw_forecast(w,0,&second));
    CHECK(first.revision!=second.revision && qw_now(w)==0 && qw_hash(w)==h);
    CHECK(!qw_forecast_valid(w,&first) && qw_forecast_valid(w,&second));
    CHECK(!qw_input(w,"counter.input",qi_point(4)));
    CHECK(!qw_forecast_valid(w,&second) && qw_assumption(w,&second,0,&a)==QW_EINAPPLICABLE);
    CHECK(!qw_preview(w,0,false) && !qw_forecast(w,0,&first) && !qw_assumption(w,&first,0,&a));
    CHECK(a.range.lo==4);
    CHECK(!qw_run(w,1) && qw_forecast_valid(w,&first));
    CHECK(!qw_run(w,2) && !qw_forecast_valid(w,&first));
    qw_free(w);

    const char *name="predict.quad";
    const char *src="#Counter:#Phenomenon & {input:%count,output:%count,evaluator:\"counter\"}\n"
                    "p:#Counter & {input:1,output:0}\nnext:#Observe & {path:\"p\",mode:\"forecast\"}\n"
                    "track:#Timeline & {low:0,high:0,rate:1}\nhit:#Crossing & {level:10}\n";
    const QkKernel *kernels[]={&k};
    QiOptions options={.kernels=kernels,.nkernels=1};
    char *diag=NULL;
    QIr *ir=qi_compile(&name,&src,1,&options,&diag);
    CHECK(ir && !qi_instantiate(ir,1,&options,&w,NULL));
    if (!ir) fprintf(stderr,"%s",diag);
    free(diag);
    if (!ir) return;
    QoStream *stream=qo_subscribe(ir,1,2);
    const QoFrame *f=NULL;
    CHECK(!qw_run(w,0) && !qw_preview(w,0,false) && !qo_sample(stream,w,NULL,&f));
    CHECK(f && f->count==2 && f->changes[1].add.kind==QO_FORECAST);
    CHECK(!qw_preview(w,0,true) && !qo_sample(stream,w,NULL,&f));
    CHECK(f && f->count==1 && f->changes[0].remove.forecast.revision==1 &&
          f->changes[0].add.forecast.revision==2 && f->time==0);
    QtPermit permit;
    CHECK(!qt_predict(w,0,20,NULL,&permit) && permit.safe==2);
    CHECK(qt_advance(w,&permit,3)==QW_ETIME && qw_now(w)==0);
    CHECK(!qt_advance(w,&permit,2) && qw_now(w)==2);
    CHECK(!qt_limit(w,20,&limit) && limit.time==4 && limit.reason==QT_KERNEL_EVENT);
    qo_unsubscribe(stream);
    qi_free(ir);
    qw_free(w);
}
