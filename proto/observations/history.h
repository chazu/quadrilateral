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

typedef struct { unsigned allowed[9]; } Catalog;

void schedule(const Plans *p,const char *name,bool loss,int cost,int period);
void storage(const Law *l,const char *name,const uint8_t *oracle,
             unsigned length,unsigned states,unsigned command_states);
void revisions(const Catalog *entries,const Law *shift,const Law *toggle,
               const Law *coupled,const Law *branch,const Law *part,bool bench);
void switch_laws(unsigned law[64][4]);
void switching(void);
void affine(const Law *mixed,const Law *shift,const Law *toggle,const Law *branch);
void restart(const Catalog *e,const Law *shift,const Law *toggle,
             const Law *branch,const Law *part);
void history(bool bench);
#endif
