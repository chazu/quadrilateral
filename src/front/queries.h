#ifndef QUAD_FRONT_QUERIES_H
#define QUAD_FRONT_QUERIES_H
#include "front/front.h"

const QfNode *qi_field(Front *f, const QfNode *node, const char *name);
const char *qi_string(Front *f, QIr *ir, const QfNode *node, const char *name);
uint32_t qi_cell_index(const QIr *ir, const char *path);
bool qi_has_role(Front *f, const InstInfo *in, const char *type);
bool qi_structural(Front *f, const InstInfo *in);
#endif
