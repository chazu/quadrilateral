#ifndef QUAD_PROTOTYPE_REFERENCE_H
#define QUAD_PROTOTYPE_REFERENCE_H
#include "engine.h"

typedef struct Reference Reference;
Reference *start_reference(const Model *m);
uint64_t reference_state(const Reference *r,unsigned lane);
void stop_reference(Reference *r);
void compare_reference(Reference *r,const Request *request,const Engine *e,const Frame *frame);

#endif
