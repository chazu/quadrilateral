#include "quad/observe.h"
#include "test.h"
#include <stdlib.h>
#include <string.h>

static QIr *program(const char *source)
{
    const char *file = "observer.quad";
    char *diag = NULL;
    QIr *ir = qi_compile(&file, &source, 1, NULL, &diag);
    if (!ir) fprintf(stderr, "%s", diag);
    free(diag);
    return ir;
}

static const char *flag =
    "#Flag: #Phenomenon & {x:bool, y:bool, law: .y == !.x}\n"
    "#Look: #Observe & {path:\"p.x\"}\n"
    "p: #Flag\n"
    "seen: #Look\n"
    "inverse: #Observe & {path:\"p.y\"}\n";

void test_observe_declared(void)
{
    QIr *ir = program(flag);
    CHECK(ir && ir->nobservations == 2);
    if (!ir || ir->nobservations != 2) { qi_free(ir); return; }
    char *text = qi_text(ir);
    CHECK(strstr(text, "observe seen: bool p.x -> p.x"));
    free(text);
    uint32_t index = qo_find(ir, "seen");
    CHECK(index == 1 && qo_find(ir, "missing") == QI_NONE);
    QWorld *w = NULL;
    CHECK(qi_instantiate(ir, 1, NULL, &w, NULL) == QW_OK);
    CHECK(qw_run(w, 0) == QW_OK);
    QoValue v;
    uint64_t hash = qw_hash(w);
    CHECK(qo_read(ir, w, index, &v) == QW_OK && v.kind == QO_TRUTH && v.truth == QO_UNKNOWN);
    CHECK(qo_read(ir, w, QI_NONE, &v) == QW_ENAME);
    CHECK(qw_hash(w) == hash);
    for (unsigned i = 1; i <= 3; i++) {
        CHECK(qw_input_set(w, "p.x", i) == QW_OK);
        CHECK(qo_read(ir, w, index, &v) == QW_OK && v.truth == i);
        CHECK(qo_read(ir, w, 0, &v) == QW_OK && v.truth == (i == 3 ? 3 : 3 - i));
    }
    qw_free(w);
    qi_free(ir);

    const char *bad[] = {
        "#F: #Phenomenon & {x:bool}\np: #F\nq: #Observe & {path:\"p.missing\"}",
        "#F: #Phenomenon & {x:%count}\np: #F\nq: #Observe & {path:\"p.x\"}"
    };
    for (unsigned i = 0; i < 2; i++) {
        char *diag = NULL;
        const char *file = "bad.quad";
        ir = qi_compile(&file, &bad[i], 1, NULL, &diag);
        CHECK(!ir && strstr(diag, "bad.quad:3:") && strstr(diag, i ? "type bool" : "unknown observation path"));
        free(diag);
        qi_free(ir);
    }
}

void test_observe_subscriptions(void)
{
    QIr *ir = program(flag);
    QWorld *w = NULL;
    CHECK(ir && qi_instantiate(ir, 1, NULL, &w, NULL) == QW_OK);
    if (!w) { qi_free(ir); return; }
    CHECK(qw_run(w, 0) == QW_OK);
    QoStream *a = qo_subscribe(ir, 1, 3), *b = qo_subscribe(ir, 2, 1);
    QoReplica *r = qo_replica(ir, 1), *v = qo_replica(ir, 2);
    const QoFrame *f, *g;
    CHECK(a && b && r && v && !qo_subscribe(ir, 0, 3));
    for (unsigned t = 0; t < 128; t++) {
        if (t % 3 == 1) CHECK(qw_input_set(w, "p.x", 1 + t % 2) == QW_OK);
        if (t % 4 == 3) CHECK(qw_run(w, t) == QW_OK);
        bool want[] = {t%4 != 2, t%4 != 0};
        CHECK(qo_sample(a, w, want, &f) == QW_OK && f->revision == t+1 && f->time == qw_now(w));
        CHECK(qo_sample(b, w, NULL, &g) == QW_OK && g->snapshot == !t);
        CHECK(qo_apply(r, g) != QW_OK && qo_revision(r) == t);
        CHECK(qo_apply(r, f) == QW_OK && qo_apply(v, g) == QW_OK);
        CHECK(qo_apply(r, f) != QW_OK && qo_revision(r) == t+1);
        for (uint32_t i = 0; i < 2; i++) {
            QoValue full;
            CHECK(qo_read(ir, w, i, &full) == QW_OK && qo_equal(*qo_at(v, i), full));
            CHECK(want[i] ? qo_equal(*qo_at(r, i), full) : qo_at(r, i)->kind == QO_ABSENT);
        }
    }
    CHECK(qo_sample(b, w, NULL, &f) == QW_OK && !f->count && f->previous == 128);
    CHECK(qo_apply(v, f) == QW_OK && qo_revision(v) == 129);
    qo_unsubscribe(a); qo_unsubscribe(b);
    qo_release(r); qo_release(v);
    qw_free(w); qi_free(ir);
}

static QkResult identity_map(QkInstance *inst, QkCall *call)
{
    (void)inst;
    (void)call;
    return QK_OK;
}

void test_observe_structure(void)
{
    const char *src =
        "#Wire: #Port & {bit:bool}\n"
        "#M: #Model & {value:bool, output:#Wire & {bit:.value}}\n"
        "#Source: #Phenomenon & {model:\"first\", first:#M, second:#M, output:#Wire}\n"
        "#Sink: #Phenomenon & {input:#Wire}\n"
        "source: #Source\nsink: #Sink & {input:source.output}\n"
        "subject: #Lifetime\n"
        "port: #Observe & {path:\"sink.input\",mode:\"binding\"}\n"
        "active: #Observe & {path:\"source\",mode:\"model\"}\n"
        "value: #Observe & {path:\"sink.input.bit\"}\n"
        "alias: #Observe & {path:\"source.first.output.bit\"}\n"
        "visible: #Observe & {path:\"source.output.bit\",lifetime:\"subject\"}\n";
    const QkKernel map = { .abi_version=QK_ABI_VERSION, .size=sizeof map, .qr_version=QR_VERSION,
        .name="identity", .flags=QK_MAP|QK_STATELESS|QK_ISOLATED, .map=identity_map };
    QIr *ir = program(src);
    if (!ir) { CHECK(false); return; }
    QWorld *w = NULL;
    CHECK(qi_instantiate(ir, 1, NULL, &w, NULL) == QW_OK);
    if (!w) { qi_free(ir); return; }
    QwPhen source, subject;
    CHECK(qw_find_phenomenon(w, "source", &source) == QW_OK);
    CHECK(qw_find_phenomenon(w, "subject", &subject) == QW_OK);
    CHECK(qw_input_set(w, "source.first.value", 1) == QW_OK);
    CHECK(qw_run(w, 0) == QW_OK);
    QoStream *s = qo_subscribe(ir, 10, 3);
    QoReplica *r = qo_replica(ir, 10);
    const QoFrame *f;
    CHECK(qo_sample(s, w, NULL, &f) == QW_OK && qo_apply(r, f) == QW_OK);
    uint32_t val = qo_find(ir,"value"), alias = qo_find(ir,"alias"), view = qo_find(ir,"visible");
    uint32_t port = qo_find(ir,"port"), model = qo_find(ir,"active");
    CHECK(qo_at(r, val)->truth == QO_FALSE && qo_at(r, alias)->truth == QO_FALSE);
    CHECK(qo_at(r, view)->kind == QO_ABSENT);
    CHECK(!strcmp(qo_at(r, port)->name, "source.first.output"));
    qw_log_changes(w, true);
    CHECK(qw_switch(w, source, "second", &map) == QW_OK);
    size_t n;
    qw_changes(w,&n);
    CHECK(n == 0);
    CHECK(qo_sample(s, w, NULL, &f) == QW_OK && qo_apply(r, f) == QW_OK);
    CHECK(!strcmp(qo_at(r, port)->name, "source.second.output"));
    CHECK(!strcmp(qo_at(r, model)->name, "second"));
    CHECK(qo_at(r, alias)->kind == QO_ABSENT && qo_at(r, val)->truth == QO_UNKNOWN);
    CHECK(qw_switch(w, source, "second", &map) != QW_OK);
    CHECK(qo_sample(s, w, NULL, &f) == QW_OK && f->count == 0 && qo_apply(r, f) == QW_OK);
    CHECK(qw_start(w, subject) == QW_OK);
    CHECK(qo_sample(s, w, NULL, &f) == QW_OK && qo_apply(r, f) == QW_OK);
    CHECK(qo_at(r, view)->lifetime == 1);
    void *snap = NULL;
    size_t size;
    CHECK(qw_snapshot(w, &snap, &size) == QW_OK);
    CHECK(qw_end(w, subject) == QW_OK && qw_start(w, subject) == QW_OK);
    CHECK(qo_sample(s, w, NULL, &f) == QW_OK && qo_apply(r, f) == QW_OK);
    CHECK(f->count == 1 && f->changes[0].remove.lifetime == 1 && f->changes[0].add.lifetime == 2);
    CHECK(qw_restore(w, snap, size) == QW_OK && qw_lifetime(w, subject) == 1);
    CHECK(qo_sample(s, w, NULL, &f) == QW_OK && qo_apply(r, f) == QW_OK);
    CHECK(qo_at(r, view)->lifetime == 1);
    free(snap);
    qo_unsubscribe(s); qo_release(r);
    qw_free(w); qi_free(ir);
}

void test_observe_resync(void)
{
    QIr *ir = program(flag);
    QWorld *w = NULL;
    CHECK(ir && qi_instantiate(ir, 3, NULL, &w, NULL) == QW_OK);
    if (!w) { qi_free(ir); return; }
    CHECK(qw_run(w, 0) == QW_OK);
    QoStream *s = qo_subscribe(ir, 22, 3);
    QoReplica *fast = qo_replica(ir, 22), *lag = qo_replica(ir, 22);
    const QoFrame *f, *g;
    void *snap = NULL;
    size_t size;
    CHECK(qw_snapshot(w, &snap, &size) == QW_OK);
    CHECK(qo_sample(s, w, NULL, &f) == QW_OK && f->snapshot && f->count == 2);
    CHECK(qo_apply(fast, f) == QW_OK && qo_apply(lag, f) == QW_OK);
    for (unsigned i = 1; i <= 7; i++) {
        CHECK(qw_input_set(w, "p.x", 1 + (i%2)) == QW_OK && qw_run(w, i) == QW_OK);
        CHECK(qo_sample(s, w, NULL, &f) == QW_OK && f->count == 2);
        CHECK(qo_apply(fast, f) == QW_OK);
        if (i == 2) {
            CHECK(qo_apply(lag, f) == QW_ESNAPSHOT && qo_revision(lag) == 1);
            CHECK(qo_follow(s, lag, &g) == QW_OK && g && !g->snapshot && g->revision == 2);
            CHECK(qo_apply(lag, g) == QW_OK && qo_apply(lag, g) != QW_OK);
        }
    }
    CHECK(qo_follow(s, lag, &g) == QW_OK && g && g->snapshot && g->revision == 8);
    QoFrame damaged = *g;
    QoChange invalid[2] = {g->changes[0], g->changes[1]};
    invalid[1].field = invalid[0].field;
    damaged.changes = invalid;
    QoValue old = *qo_at(lag, 0);
    CHECK(qo_apply(lag, &damaged) != QW_OK && qo_equal(*qo_at(lag, 0), old) && qo_revision(lag) == 2);
    CHECK(qo_apply(lag, g) == QW_OK);
    CHECK(qo_follow(s, fast, &g) == QW_OK && !g);
    for (unsigned j = 0; j < 2; j++) CHECK(qo_equal(*qo_at(lag,j), *qo_at(fast,j)));
    for (unsigned i = 0; i < 3; i++) {
        CHECK(qw_restore(w, snap, size) == QW_OK);
        CHECK(qo_sample(s, w, NULL, &f) == QW_OK && f->snapshot && f->lineage == i+2 && f->time == 0);
        CHECK(qo_apply(fast, f) == QW_OK);
    }
    CHECK(qo_follow(s, lag, &g) == QW_OK && g && g->lineage == 4 && g->revision == 11 && g->snapshot);
    CHECK(qo_apply(lag, g) == QW_OK && qo_at(lag,0)->truth == QO_UNKNOWN);
    free(snap);
    qo_unsubscribe(s); qo_release(fast); qo_release(lag);
    qw_free(w); qi_free(ir);
}

void test_observe_locality(void)
{
    const char *src =
        "#F: #Phenomenon & {x:bool, y:bool, law: .y == !.x}\n"
        "a:#F\nb:#F\n"
        "left:#Observe & {path:\"a.y\"}\n"
        "right:#Observe & {path:\"b.y\"}\n";
    QIr *ir = program(src);
    QWorld *w = NULL;
    CHECK(ir && qi_instantiate(ir, 1, NULL, &w, NULL) == QW_OK);
    if (!w) { qi_free(ir); return; }
    QoStream *stream = qo_subscribe(ir, 1, 2);
    QoReplica *r = qo_replica(ir, 1);
    const QoFrame *f;
    CHECK(qw_run(w, 0) == QW_OK);
    CHECK(qo_sample(stream, w, NULL, &f) == QW_OK && qo_apply(r, f) == QW_OK && f->reads == 2);
    unsigned reads = 0;
    for (unsigned i = 0; i < 256; i++) {
        CHECK(qw_input_set(w, i%2 ? "a.x" : "b.x", (i / 2)%2 + 1) == QW_OK);
        CHECK(qo_sample(stream, w, NULL, &f) == QW_OK && qo_apply(r, f) == QW_OK);
        CHECK(f->reads == 1 && f->invalidations == 1);
        reads += f->reads;
        for (uint32_t j = 0; j < 2; j++) {
            QoValue current;
            CHECK(qo_read(ir, w, j, &current) == QW_OK && qo_equal(current, *qo_at(r,j)));
        }
        CHECK(qo_sample(stream, w, NULL, &f) == QW_OK && !f->reads && !f->count);
        CHECK(qo_apply(r, f) == QW_OK);
    }
    CHECK(reads == 256);
    QWorld *branch = NULL;
    CHECK(qi_instantiate(ir, 1, NULL, &branch, NULL) == QW_OK);
    QwCall call = { .kind=QW_CALL_INPUT_SET, .target="a.x", .mask=1 };
    CHECK(qw_batch(&w, branch, &call, 1, NULL) == QW_OK);
    CHECK(qo_sample(stream, w, NULL, &f) == QW_OK && f->reads == 2 && qo_apply(r, f) == QW_OK);
    CHECK(qo_at(r, 0)->truth == QO_TRUE);
    qo_unsubscribe(stream); qo_release(r);
    qw_free(w); qi_free(ir);
}

void test_observe_quantity(void)
{
    const char *src =
        "%span: {dimension:\"m\", scale:-3}\n"
        "#Wire:#Port & {value:%span}\n"
        "#Meter:#Phenomenon & {x:%span, y:%span @derived, alias:#Wire & {value:.y}, law:.y == .x/4}\n"
        "#Read:#Observe & {kind:\"%span\",path:\"mtr.alias.value\"}\n"
        "mtr:#Meter\n"
        "fine:#Read & {mode:\"decimal\"}\n"
        "whole:#Read & {mode:\"quanta\"}\n"
        "positive:#Read & {mode:\"at_least\",threshold:%span & 1mm}\n"
        "raw:#Read & {mode:\"quanta\"}\n"
        "large:#Observe & {path:\"mtr.x\",kind:\"%span\",mode:\"decimal\"}\n";
    QIr *ir = program(src);
    if (!ir) { CHECK(false); return; }
    QWorld *w = NULL;
    CHECK(qi_instantiate(ir, 1, NULL, &w, NULL) == QW_OK);
    if (!w) { qi_free(ir); return; }
    CHECK(qw_run(w, 0) == QW_OK);
    QoStream *s = qo_subscribe(ir, 1, 2);
    QoReplica *r = qo_replica(ir, 1);
    const QoFrame *f;
    uint32_t q = qo_find(ir, "whole"), d = qo_find(ir, "fine"), t = qo_find(ir, "positive");
    for (int lo = -8; lo <= 8; lo++) for (int hi = lo; hi <= 9; hi++) {
        CHECK(qw_input(w, "mtr.x", (QInterval){lo,hi}) == QW_OK);
        CHECK(qo_sample(s, w, NULL, &f) == QW_OK && qo_apply(r, f) == QW_OK);
        QInterval a = qw_get(w, "mtr.y");
        const QoValue *x = qo_at(r, q), *y = qo_at(r, d);
        CHECK(x->kind == QO_QUANTA && x->quanta.lo == a.lo && x->quanta.hi == a.hi && x->unit->scale == -3);
        CHECK(a.lo == lo/4-(lo%4<0) && a.hi == hi/4+(hi%4>0));
        CHECK(y->kind == QO_DECIMAL && qd_iv_eq(y->decimal, qw_get_dec(w, "mtr.y")));
        CHECK(qd_iv_eq(y->decimal,(QDecIv){qd_make(lo*25,-5,0),qd_make(hi*25,-5,0)}));
        CHECK(qo_at(r,t)->truth == (lo>=4 ? QO_TRUE : hi<4 ? QO_FALSE : QO_UNKNOWN));
    }
    int64_t big = INT64_C(1234567890123456789);
    CHECK(qw_input(w, "mtr.x", qi_point(big)) == QW_OK);
    QoValue v;
    CHECK(qo_read(ir, w, qo_find(ir, "large"), &v) == QW_OK);
    CHECK(qd_iv_eq(v.decimal, (QDecIv){qd_make(big/10,-2,0), qd_make(big/10+1,-2,0)}));
    qo_unsubscribe(s); qo_release(r);
    qw_free(w); qi_free(ir);
}
