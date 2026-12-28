#ifndef QUAD_INTERFACE_RULES_H
#define QUAD_INTERFACE_RULES_H
#include "lab.h"

/* Bit i of a set names arc (i/3,i%3). The compiled table holds every
 * result compatible with each pair of input rows. */
enum { NODES=3, ARCS=9, SETS=1<<ARCS };
typedef enum { COUNTED, DISTINCT, RECURSIVE, DELAYED } RuleMode;
typedef struct { RuleMode mode; unsigned out[ARCS][ARCS]; } Rule;
typedef struct { int64_t n[ARCS]; } Weights;

bool evidence(Front *f,const char *key,unsigned *arc);
void early(void);
void joint(void);
Front *programs(const char *extra);
bool contract(Front *f,const char *name,RuleMode *mode);
bool lower_rule(Front *f,const char *name,Rule *rule);
Weights join_counts(const Rule *rule,Weights left,Weights right);
unsigned presence(Weights counts);
typedef struct { unsigned before, after, remove, add; } Difference;
unsigned step_rule(const Rule *r,unsigned left,unsigned right);
unsigned close_rule(const Rule *r,unsigned base);
Difference revise(const Rule *r,unsigned base,unsigned closed,unsigned next);
void primitives(void);
void recursion(void);

#endif
