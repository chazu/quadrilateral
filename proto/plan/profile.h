#ifndef QUAD_PROFILE_H
#define QUAD_PROFILE_H
#include "../observations/check.h"
#include <inttypes.h>

typedef struct {
    Front *front;
    const InstInfo *plan;
    const char *policy;
    FILE *file;
    bool verify, quiet, snapshots;
    unsigned line;
    uint64_t tick, revision, work, changes, peak;
    char *buf;
    size_t cap;
    char *arg[10];
} Profile;

int specialized(Front *f,const char *verb,const char *trace,const char *policy,bool verify,bool quiet,unsigned workers);
const char *param(Profile *p,const char *key);
bool scalar(Profile *p,const char *key,unsigned max,unsigned *out);
bool natural(const char *s,unsigned max,unsigned *out);
int request(Profile *p);
bool affine_plan(Profile *p);
bool word_plan(Profile *p);
bool interval_plan(Profile *p);
#endif
