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
