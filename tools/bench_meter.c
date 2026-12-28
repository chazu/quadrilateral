#include "bench_meter.h"
#include <pthread.h>
#include <stdint.h>

/* The experiment admits no physical kernels or external callbacks.
 * No pointer crosses the measured allocation boundary. A separate
 * registry makes an unmatched free a failed test. */
typedef struct { void *ptr; size_t bytes; } Slot;
static Slot slots[8192];
static size_t used,live,peak;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;

static void *record(void *p, size_t bytes)
{
    if (!p) return NULL;
    pthread_mutex_lock(&lock);
    if (used==sizeof slots/sizeof slots[0] || bytes>SIZE_MAX-live) abort();
    slots[used++]=(Slot){p,bytes};
    live+=bytes;
    if (live>peak) peak=live;
    pthread_mutex_unlock(&lock);
    return p;
}

void *meter_malloc(size_t n) { return record(malloc(n),n); }
void *meter_calloc(size_t n, size_t size) { return record(calloc(n,size),n*size); }
void meter_free(void *p)
{
    if (!p) return;
    pthread_mutex_lock(&lock);
    size_t j=0;
    while (j<used && slots[j].ptr!=p) j++;
    if (j==used) abort();
    live-=slots[j].bytes;
    slots[j]=slots[--used];
    pthread_mutex_unlock(&lock);
    free(p);
}

/* Read the totals only between requests, after all workers finish. */
size_t meter_live(void) { return live; }
size_t meter_peak(void) { return peak; }
void meter_reset(void) { peak=live; }
