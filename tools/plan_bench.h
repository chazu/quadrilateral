#ifndef QUAD_PLAN_BENCH_H
#define QUAD_PLAN_BENCH_H
#include "quad/fidelity.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr,"benchmark failed at %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
enum { STEPS=128, ROUNDS=5, BUDGET_US=1000, BUDGET_B=1<<20, METHOD_COUNT=12 };
typedef enum { SPARSE, ALL, CLUSTER, SCATTER, DENSE, REENCODED, PROMOTION, SENSOR, JOIN, CYCLE } Shape;
typedef struct { const char *law; unsigned lanes; Shape shape; } Family;
typedef struct {
    QpInput in;
    QpSelection select;
} Action;
typedef struct {
    QIr *ir;
    char name[64];
    unsigned steps, requests;
    uint32_t lanes[3];
    Action actions[4*STEPS+4];
    uint64_t differences, patches, blocks, compile, generate;
} Workload;
extern const Family cases[18];
uint64_t bench_ns(void);
void prepare(Workload *w, Family family, bool quick);
void finish(Workload *w);
typedef struct Oracle Oracle;
Oracle *ground(const QIr *ir);
void ground_step(Oracle *o, const QiRelation *r, const Action *a);
void ground_check(const Oracle *o, const QiRelation *r, const QpMonitor *m, bool control, bool damage);
void ground_free(Oracle *o);
#endif
