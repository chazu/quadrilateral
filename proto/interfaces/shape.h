#ifndef QUAD_INTERFACE_SHAPE_H
#define QUAD_INTERFACE_SHAPE_H
#include "rules.h"

/* Each factor links two labels. A true transpose exchanges row and
 * column in that factor of the resulting matrix product. */
typedef struct { bool left, right; } Shape;
bool recognize(Front *f,const char *name,Shape *out);
void indexed(void);
void shape(void);

#endif
