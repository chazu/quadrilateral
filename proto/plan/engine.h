#ifndef QUAD_PROTOTYPE_ENGINE_H
#define QUAD_PROTOTYPE_ENGINE_H

#include "plan.h"

typedef enum { AUTO, CONTINUOUS, INCREMENTAL, DEFERRED, COMPOSED, POLICIES } Policy;
extern const char *const policy_name[POLICIES];

typedef struct { unsigned lane, symbol; } Patch;
/* The default plus exceptions represents one full simultaneous input.
 * On a watch line only the lane column matters. */
typedef struct { bool step, all; unsigned base, count, fields; Patch *patch; } Request;
typedef struct { unsigned lane; uint64_t tuples; } Row;
typedef struct { unsigned lane; uint64_t remove, add; } Delta;
typedef struct { const char *name; unsigned arc; int64_t change; } RuleChange;
typedef struct {
    unsigned nrelations;
    const RuleChange *relations;
    uint64_t tick, revision, transitions, restored, validations, guard_work;
    Policy policy;
    unsigned parts[POLICIES];
    const char *reason;
    const char *representation, *previous_model;
    uint64_t map_work, promoted;
    size_t switch_bytes;
    unsigned count, previous_fields, fields, demand, history, packed;
    const Delta *changes;
} Frame;

typedef struct Engine Engine;
Engine *start_engine(const Model *m,const Proof *p,Policy mode);
void stop_engine(Engine *e);
/* The caller supplies sorted, distinct lanes. On refusal no state or
 * revision changes. The next accepted request replaces the frame. */
bool execute(Engine *e,const Request *in,Frame *out,char *why,size_t length);
void check_representation(const Engine *e,unsigned lane,uint64_t actual);
/* Use these two phases only with an unchanged request and engine.
 * The parallel coordinator validates every partition before any advance. */
bool prepare(const Engine *e,const Request *in,Frame *f,char *why,size_t length);
void accept_request(Engine *e,const Request *in,Frame *f);
unsigned engine_lanes(const Engine *e);
size_t retained(const Engine *e);
size_t allocated(const Engine *e);
const Row *current_view(const Engine *e,unsigned *count);
#endif
