#ifndef QUAD_COMPOSE_H
#define QUAD_COMPOSE_H
#include "engine.h"

typedef struct Network Network;
Network *network_new(const Model *m,const Proof *p);
void network_free(Network *net);
size_t network_overhead(void);
unsigned network_history(const Network *net);
size_t network_bytes(const Network *net);
void network_explain(const Model *m,const Proof *p,FILE *out);
void network_step(Network *net,const Request *in,unsigned demand,Frame *frame);
uint64_t network_read(Network *net,unsigned lane,Frame *frame);
#endif
