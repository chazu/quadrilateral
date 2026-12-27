#ifndef QUAD_OBSERVATION_CHECK_H
#define QUAD_OBSERVATION_CHECK_H
#include "front/front.h"
#include "quad/ir.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define WORLD(x) CHECK((x) == QW_OK)
Front *load_source(const char *path, const char *extra);
void diagnostics(Front *f);
bool structural_only(const Front *f,const InstInfo *instance);
void relations(void);
void observers(void);
void limits(void);
void structures(void);
void recovery(void);
void trace_cost(bool bench);
void dynamic(bool bench);
void moving(bool bench);
#endif
