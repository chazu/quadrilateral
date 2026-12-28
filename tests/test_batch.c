#include "test.h"
#include "quad/world.h"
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
