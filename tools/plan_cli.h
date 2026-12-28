#ifndef QUAD_PLAN_CLI_H
#define QUAD_PLAN_CLI_H
#include "quad/plan.h"
typedef struct {
    const char *from, *to, *input;
    bool joint;
} PlanArgs;
int plan_run(const QIr *ir, const PlanArgs *opt);
#endif
