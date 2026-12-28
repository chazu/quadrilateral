#ifndef QUAD_PROTOTYPE_PLAN_H
#define QUAD_PROTOTYPE_PLAN_H

#include "../interfaces/projection.h"

enum {
    REGISTERS=6, CONTROLS=3, OUTPUTS=6, STATES=1<<REGISTERS,
    COMMANDS=1<<CONTROLS, LETTERS=2*COMMANDS, BELIEFS=256,
    MAX_HISTORY=256, MAX_LANES=1048576, UNBOUNDED=UINT32_MAX
};

typedef struct {
    const char *name;
    unsigned cell;
} Field;

typedef struct {
    struct Rules *rules;
    struct Fidelity *fidelity;
    const char *subject;
    Front *front;
    QIr *ir;
    unsigned lanes, capacity, bits, controls, outputs, readings;
    Field before[REGISTERS], after[REGISTERS], command[CONTROLS], observe[OUTPUTS], sensor;
    uint64_t initial;
    /* The input rows live on the old boundary. Sensor packets describe
     * the successor. A joint answer is a set of tuples, one bit per tuple. */
    uint64_t post[STATES][COMMANDS], filter[2];
    unsigned value[STATES], reading[STATES];
    unsigned width, work;
} Model;

typedef struct {
    unsigned count, classes, letters;
    uint64_t belief[BELIEFS], result[BELIEFS];
    /* Entry zero denotes impossible evidence. The initial entry is one. */
    uint8_t next[BELIEFS][LETTERS], rep[BELIEFS], symbol[LETTERS];
    unsigned full, requested, blind, blind_requested, recovery;
    unsigned fields, window[1<<OUTPUTS];
    unsigned code_bits, codes;
    uint8_t encode[LETTERS], decode[LETTERS];
    bool branching, conditional;
    const char *blocked;
} Proof;

static inline uint64_t bit(unsigned i) { return UINT64_C(1)<<i; }
static inline unsigned take_bit(uint64_t *set)
{
    unsigned i=(unsigned)__builtin_ctzll(*set);
    *set&=*set-1;
    return i;
}

/* Keep the original bit positions. Distinct tuples that project to the
 * same value contribute one membership fact. */
static inline uint64_t project_tuples(uint64_t tuples,unsigned fields)
{
    uint64_t result=0;
    while (tuples) result|=bit(take_bit(&tuples)&fields);
    return result;
}

const char *plan_text(Front *f,const QfNode *n,const char *name);
Front *open_program(const char *file);
bool compile_boolean(Model *m,Front *f);
bool compile_model(Model *m,const char *file);
bool compile_source(Model *m,const char *file,const char *src);
void free_model(Model *m);
bool analyze(const Model *m,Proof *p);
void explain(const Model *m,const Proof *p,FILE *out);
void witness(const Model *m,Proof *p,FILE *out);
#endif
