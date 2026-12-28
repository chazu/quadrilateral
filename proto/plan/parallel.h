#ifndef QUAD_PARALLEL_H
#define QUAD_PARALLEL_H
#include "reference.h"

enum { MAX_WORKERS=16 };
typedef struct Team Team;
Team *team_new(const Model *m,const Proof *p,Policy policy,unsigned workers);
void team_free(Team *t);
size_t team_payload(const Team *t);
size_t team_allocated(const Team *t);
bool team_execute(Team *t,const Request *in,Frame *out,char *why,size_t length);
void compare_serial(const Engine *e,const Frame *f,const Engine *serial,const Frame *ref,const Reference *oracle);
void compare_team(const Team *t,const Frame *frame,const Engine *serial,const Frame *ref,const Reference *oracle);
#endif
