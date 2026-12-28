#ifndef QUAD_TIME_PLAN_H
#define QUAD_TIME_PLAN_H
#include "profile.h"
#include "../interfaces/trajectory.h"

enum { EVENTS=16, INPUT_LIMIT=64, MAX_TIME=1000000, MAX_RATE=100 };
typedef enum { INCONSISTENT, EXCLUDED, POSSIBLE, FORCED } Verdict;
typedef struct {
    Verdict verdict;
    int earliest, latest;  /* Offsets in movement units, divide by rate. */
} Window;
typedef struct { int at, rate; } Interrupt;
typedef struct {
    unsigned count, pending;
    const char *name[EVENTS];
    Summary past[EVENTS];
    int level[EVENTS], now, rate;
    Interrupt change[INPUT_LIMIT];
    uint64_t revision, certificate;
    int safe;
} Timeline;
typedef struct {
    int end, safe;
    Window event[EVENTS];
} Forecast;

Window event_window(int low,int high,int duration,int end_low,int end_high,int threshold);
bool issue(Timeline *s,int end,const int *bounds,Forecast *f);
bool announce(Timeline *s,int time,int rate);
bool skip(Timeline *s,uint64_t token,int time);
bool sample_time(Timeline *s,int time,int lo,int hi);
bool time_plan(Profile *p);
#endif
