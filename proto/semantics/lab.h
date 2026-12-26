#ifndef QUAD_SEMANTICS_LAB_H
#define QUAD_SEMANTICS_LAB_H

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include "quad/world.h"

#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expr); exit(1); \
} } while (0)
#define NET(call) REQUIRE((call) == QN_OK)
#define WORLD(call) REQUIRE((call) == QW_OK)

/* Valid states encode (x, y=2-x, phase, tag). Inputs encode (u, elapsed). */
enum { STATES = 12, INPUTS = 4 };
typedef struct { int state, event; } Outcome;
typedef struct { Outcome row[STATES][INPUTS]; } Relation;
static inline int state(int x, int phase, int tag) { return 4*x + 2*phase + tag; }
static inline int phase(int s) { return (s / 2) % 2; }
static inline int tag(int s) { return s % 2; }

void check_logic(void);
void check_relation(Relation *r);
void check_commits(const Relation *r);
const QkKernel *clock_source(void);
void check_deltas(void);
void check_fidelity(const Relation *r);
#endif
