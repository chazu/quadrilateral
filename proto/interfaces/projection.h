#ifndef QUAD_INTERFACE_PROJECTION_H
#define QUAD_INTERFACE_PROJECTION_H

#include "lab.h"

enum { BOOL_CELLS=60, BAG=8, TUPLES=1<<BAG };
typedef struct Projection Projection;
typedef struct { uint64_t count, witness; } Answer;

/* One bit per IR cell. The output row packs the selected cells in IR
 * order, low bit first. A witness is valid only for a positive count. */
Projection *project(const QIr *ir,uint64_t keep);
void release(Projection *p);
unsigned width(const Projection *p);
unsigned gates(const Projection *p);
Answer answer(const Projection *p,unsigned row);
void evaluate(Projection *p,const uint8_t *domains);

#endif
