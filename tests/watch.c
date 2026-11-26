#include <stdbool.h>
#include <stdio.h>

#include "quad/world.h"
#include "test.h"

/* The watchdog of t_watch (see test.h). The world advances each running
 * kernel at each boundary, so the kernel counts the steps in advance. After
 * `left` steps it gives QK_ERROR, and the run stops at once. Its horizon has
 * no limit, so it changes no step. */
static uint64_t left;
static QkSlot slot;
static char one;

static QkResult watch_create(const QkKernel *self, const QkHost *h, QkCall *call, QkInstance **out)
{
    (void) self;
    (void) h;
    (void) call;
    *out = (QkInstance *) (void *) &one;
    return QK_OK;
}

static void watch_destroy(QkInstance *inst) { (void) inst; }

static QkResult watch_predict(QkInstance *inst, QkCall *call, QkPrediction *out)
{
    (void) inst;
    (void) call;
    out->horizon = out->event_lo = out->event_hi = QK_NO_TIME;
    return QK_OK;
}

static QkResult watch_advance(QkInstance *inst, QkCall *call, int64_t to)
{
    (void) inst;
    (void) call;
    (void) to;
    if (!left) {
        fprintf(stderr, "t_watch: the test takes too many steps\n");
        return QK_ERROR;
    }
    left--;
    return QK_OK;
}

static const QkKernel watch = {
    .abi_version = QK_ABI_VERSION, .size = sizeof(QkKernel), .qr_version = QR_VERSION, .name = "test.watch",
    .flags = QK_EVOLVE | QK_STATELESS | QK_PORTABLE, .slots = &slot, .nslots = 1, .create = watch_create,
    .destroy = watch_destroy, .predict = watch_predict, .advance = watch_advance,
};

bool t_watch(QWorld *w, const char *path, const char *dimension, int scale, uint64_t most)
{
    /* The watchdog has a phenomenon of its own, because a phenomenon has one kernel: its cell is a one-way copy
     * of the cell that it watches */
    QwPhen p;
    QwKind kind;
    QnCell cell, copy;
    const int part = qw_find(w, path, &cell) != QW_OK                                  ? 1
                     : qw_phenomenon(w, "test_watch", &p) != QW_OK                      ? 2
                     : qw_anonymous_kind(w, dimension, scale, &kind) != QW_OK ? 3
                     : qw_derived_cell(w, "test_watch.copy", kind, qi_top(), &copy) != QW_OK  ? 4
                     : qn_compute(qw_net(w), QN_COPY, copy, cell, 0, NULL) != QN_OK          ? 5
                                                                                           : 0;
    if (part) {
        fprintf(stderr, "t_watch: part %d: %s\n", part, qw_error(w));
        return false;
    }
    slot = (QkSlot) { "copy", QK_IN, dimension, (int8_t) scale, { Q_NINF, Q_INF } };
    left = most;
    if (qw_attach(w, p, &watch) == QW_OK) return true;
    fprintf(stderr, "t_watch: %s\n", qw_error(w));
    return false;
}
