#ifndef QUAD_FIDELITY_H
#define QUAD_FIDELITY_H
#include "plan.h"

enum { REPRESENTATIONS=16 };
typedef struct {
    const char *name,*blocked;
    unsigned keep, cost, width, fields, depth;
    uint8_t encode[STATES], value[STATES], next[STATES][COMMANDS];
    uint64_t fiber[STATES];
} Representation;

typedef struct Fidelity {
    unsigned count, required, history;
    const char *fallback;
    Representation item[REPRESENTATIONS];
} Fidelity;

bool compile_fidelity(Model *m,const InstInfo **order);
bool prove_fidelity(const Model *m,Fidelity *f);
void explain_fidelity(const Model *m,FILE *out);
const Representation *select_representation(const Fidelity *f,unsigned demand);
unsigned reconstruct(const Model *m,const Representation *r,unsigned code,
                     const uint8_t *inputs,unsigned count,uint64_t *work);
#endif
