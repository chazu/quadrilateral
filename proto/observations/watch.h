#ifndef QUAD_WATCH_H
#define QUAD_WATCH_H
#include "front/front.h"

/* Research API. One immutable plan and world per stream. The IR and
 * resolved source and world must outlive all frames. Frames are local
 * to a subscription. Borrowed names are compared by content. */
enum { MAX_WATCH = 32, MAX_DEP = 64 };
typedef enum { TRUTH, MODEL_NAME, BINDING, QUANTA, DECIMAL } Mode;
typedef struct {
    const char *key, *path, *lifetime;
    Mode mode;
    uint32_t index;             /* IR cell, phenomenon or port */
    bool refresh;                /* dependencies touch a native operation */
    uint64_t bases, models;     /* conservative dependency closure */
} Watch;
typedef struct {
    const QIr *ir;
    unsigned count;
    Watch watch[MAX_WATCH];
} Plan;
typedef struct {
    enum { ABSENT, SYMBOL, FIXED_INTERVAL, DECIMAL_INTERVAL } tag;
    union { const char *symbol; QInterval fixed; QDecIv decimal; };
} Value;
typedef struct {
    const Plan *plan;
    uint64_t enabled;             /* subset of stable keys */
    uint64_t subscription, revision;
    int64_t time;
    Value values[MAX_WATCH];
} View;
typedef struct {
    View last;
    QWorld *world;
    uint64_t epoch;
    QwPhen guard[MAX_WATCH];
    bool indexed;
    QnCell cells[MAX_DEP];
    uint32_t ir_index[MAX_DEP];
    const char *active[MAX_DEP];
} Stream;
typedef struct {
    const Plan *plan;
    uint64_t enabled;
    uint64_t subscription, previous, revision;
    int64_t time;
    bool resync;
    unsigned reads, count;
    struct { unsigned key; Value remove, add; } pair[MAX_WATCH];
} Frame;

/* Compile ordinary #Watch instances against this world's typed IR.
 * The caller requests a full read on restore or a discontinuity in logging.
 * Sample only after successful settlement. Keep logging on and do not
 * discard unseen entries without reporting the cut. */
bool compile_plan(Front *f, const QIr *ir, Plan *out);
/* Initialize each replica with a copy of s->last after subscribing. */
bool subscribe(Stream *s, const Plan *plan, QWorld *w);
/* Optional fast path for stable cell names. Model guards still use
 * the current port binding. Rebuild after a structural change. */
void index_cells(Stream *s);
Frame sample(Stream *s, bool resync);
/* ABSENT means no row. Widening always reads newly required
 * values. Dropping a key retracts its last fact without reading it. */
Frame sample_selected(Stream *s, uint64_t enabled, bool resync);
/* The caller supplies the greatest discarded epoch in this log.
 * A restore or break in logging still requires an explicit resync. */
Frame sample_retained(Stream *s,uint64_t enabled,bool resync,uint64_t discarded);
bool apply_frame(View *v, const Frame *frame);

/* Cross-check the finite model in limits.c. */
void check_commands(const Plan *p, const QiOptions *opts, unsigned published);
#endif
