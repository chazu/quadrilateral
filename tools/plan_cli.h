#ifndef QUAD_PLAN_CLI_H
#define QUAD_PLAN_CLI_H
#include "quad/plan.h"
typedef struct {
    const char *from, *to, *input;
    const char *trace, *policy, *commit;
    uint64_t promotion_limit, seed;
    const QiOptions *options;
    unsigned workers;
    bool joint, verify, quiet;
} PlanArgs;
int plan_run(const QIr *ir, const PlanArgs *opt);
void print_relations(const QiRelations *s, const QrelFrame *f);
int time_trace(const QIr *ir, QWorld *w, const PlanArgs *args);
int commit_trace(const QIr *ir, const QiOptions *opt, uint64_t seed, const PlanArgs *args);
int symbolic_trace(const QIr *ir, const PlanArgs *args);
#endif
