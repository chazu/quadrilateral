#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quad/world.h"
#include "test.h"

/* The watchdog of t_steps (see test.h). The world advances each running
 * kernel at each boundary, so the kernel counts the steps in advance. After
 * its count it gives QK_ERROR, and the run stops at once. It has no slot and
 * no horizon, so it changes no step. Each world has its own count. */
struct QkInstance { uint64_t left; };

static uint64_t pending;   /* the count for the next instance */

static QkResult watch_create(const QkKernel *self, const QkHost *h, QkCall *call, QkInstance **out)
{
    (void) self;
    (void) h;
    (void) call;
    *out = malloc(sizeof **out);
    if (!*out) return QK_ERROR;
    (*out)->left = pending;
    return QK_OK;
}

static void watch_destroy(QkInstance *inst) { free(inst); }

static QkResult watch_predict(QkInstance *inst, QkCall *call, QkPrediction *out)
{
    (void) inst;
    (void) call;
    out->horizon = out->event_lo = out->event_hi = QK_NO_TIME;
    return QK_OK;
}

static QkResult watch_advance(QkInstance *inst, QkCall *call, int64_t to)
{
    (void) call;
    (void) to;
    if (!inst->left) {
        fprintf(stderr, "t_steps: the test takes too many steps\n");
        return QK_ERROR;
    }
    inst->left--;
    return QK_OK;
}

/* The count is state: a snapshot keeps it */
static size_t watch_save(QkInstance *inst, void *buf, size_t len)
{
    if (buf && len >= sizeof inst->left) memcpy(buf, &inst->left, sizeof inst->left);
    return sizeof inst->left;
}

static QkResult watch_restore(QkInstance *inst, const void *buf, size_t len)
{
    if (len != sizeof inst->left) return QK_ERROR;
    memcpy(&inst->left, buf, sizeof inst->left);
    return QK_OK;
}

static const QkKernel watch = {
    .abi_version = QK_ABI_VERSION, .size = sizeof(QkKernel), .qr_version = QR_VERSION, .name = "test.watch",
    .flags = QK_EVOLVE | QK_PORTABLE, .nslots = 0, .create = watch_create, .destroy = watch_destroy,
    .predict = watch_predict, .advance = watch_advance, .save = watch_save, .restore = watch_restore,
};

bool t_steps(QWorld *w, uint64_t most)
{
    /* The watchdog has a phenomenon of its own, because a phenomenon has one kernel */
    QwPhen p;
    if (qw_phenomenon(w, "test_watch", &p) != QW_OK) {
        fprintf(stderr, "t_steps: %s\n", qw_error(w));
        return false;
    }
    pending = most;
    if (qw_attach(w, p, &watch) == QW_OK) return true;
    fprintf(stderr, "t_steps: %s\n", qw_error(w));
    return false;
}
