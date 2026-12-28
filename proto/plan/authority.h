#ifndef QUAD_AUTHORITY_H
#define QUAD_AUTHORITY_H
#include "plan.h"

typedef struct {
    uint64_t winning;
    uint8_t decision[STATES][COMMANDS];
    unsigned round[STATES], obstacle[STATES];
} Strategy;

bool strategy(const Model *m,Strategy *s);
void explain_strategy(const Model *m,const Strategy *s,FILE *out);
bool commit_trace(const Model *m,const Strategy *s,FILE *input,bool verify,bool quiet);
#endif
