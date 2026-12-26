#ifndef QUAD_HISTORY_H
#define QUAD_HISTORY_H
#include "check.h"

enum { STATES=8, MAX_H=4, MASKS=1<<(2*MAX_H+1) };
typedef struct {
    unsigned n;
    unsigned post[STATES][2]; /* Sets of successors. */
    unsigned reading[STATES], answer[STATES];
} Law;

/* In chronological order from the low bit: O0, U1, O1, ..., Uh, Oh. */
typedef struct {
    unsigned h;
    bool sufficient[MASKS];
} Plans;

void schedule(const Plans *p,const char *name,bool loss,int cost,int period);
void history(bool bench);
#endif
