#ifndef QUAD_RESEARCH_LINEAR_H
#define QUAD_RESEARCH_LINEAR_H
#include "check.h"

enum { WIDTH=60, DRIVE=60, BIAS=61, SENSOR=60, QUERY=61, ROLES=62,
       LOCAL=10, MAX_CELLS=256 };
typedef struct { uint64_t v[WIDTH]; unsigned n; } Span;
typedef struct {
    unsigned n;
    uint64_t column[ROLES], reading, target;
    Span noise;
} Affine;
enum { OMIT=2, NEVER=WIDTH+1 };
typedef struct { uint64_t point; Span diff; bool impossible; } Belief;

bool qa_lower(const QIr *ir,Affine *a);
Belief qa_initial(unsigned n);
uint64_t qa_image(const Affine *a,uint64_t x);
void qa_step(const Affine *a,Belief *b,unsigned command);
unsigned qa_read_bit(uint64_t form,uint64_t x);
void qa_observe(const Affine *a,Belief *b,unsigned value);
bool qa_known(const Affine *a,const Belief *b,bool full);
unsigned qa_horizon(const Affine *a,bool drive,bool sensor,bool full);
uint64_t qa_reduce(const Span *s,uint64_t x);
#endif
