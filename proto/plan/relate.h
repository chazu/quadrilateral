#ifndef QUAD_PLAN_RELATE_H
#define QUAD_PLAN_RELATE_H
#include "engine.h"
#include "../interfaces/rules.h"

typedef struct RelationState RelationState;
bool compile_rules(Model *m,const InstInfo **order);
bool admit_rules(const Model *m,const Proof *p);
void explain_rules(const Model *m,FILE *out);
RelationState *new_relations(const Model *m);
size_t relation_size(void);
void publish_partitions(RelationState *s,const Engine *const *parts,const Frame *frames,unsigned n,
                        Frame *f,bool advance);
void publish_relations(RelationState *s,const Engine *e,Frame *f,bool advance);
void check_relations(RelationState *ref,const Engine *e,const Frame *f,bool advance);
#endif
