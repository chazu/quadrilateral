#ifndef QUAD_FOCUS_H
#define QUAD_FOCUS_H
#include "watch.h"

/* Shared catalog and world bridge for both host experiments. */
typedef struct {
    Plan plan;
    QiOptions opts;
    uint64_t fine_keys;
    unsigned total, detail, binding, model, audit;
} Fixture;

void nonlinear(const Fixture *f, bool bench);
void verify_delta(const Fixture *f, Frame *d, View *replica, int *count,
                  bool fine, uint64_t demand, bool total, bool detail, bool audit);
#endif
