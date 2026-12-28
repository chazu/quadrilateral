#ifndef QUAD_TIME_H
#define QUAD_TIME_H
#include "quad/ir.h"

/* A continuous scalar with speed at most rate quanta per world tick.
 * Offsets in a window use movement units. Divide by the speed for time. */
typedef enum { QT_INCONSISTENT, QT_EXCLUDED, QT_POSSIBLE, QT_FORCED } QtVerdict;
typedef struct { QtVerdict verdict; int64_t earliest, latest; } QtWindow;
typedef struct QiTimeline {
    const char *name;
    QInterval initial;
    uint32_t rate, history, ahead;
    const char *watch;
    uint32_t dependency;
} QiTimeline;

typedef struct {
    uint32_t timeline;
    uint64_t lineage, revision;
    int64_t start, end, safe;
} QtPermit;

typedef struct {
    QtPermit permit;
    QtWindow hit;
    uint32_t divisor;
    bool tentative, sealed;
} QtEvent;

typedef enum {
    QT_REQUEST, QT_RATE_CHANGE, QT_POSSIBLE_HIT, QT_UNRESOLVED,
    QT_KERNEL_HORIZON, QT_KERNEL_EVENT
} QtReason;
typedef struct {
    int64_t time;
    QtReason reason;
    uint32_t timeline, observation;
    QwPhen producer;
} QtLimit;

const char *qt_reason(QtReason reason);
QwStatus qt_limit(QWorld *w, int64_t until, QtLimit *out);
QwStatus qt_sample(QWorld *w, uint32_t timeline, int64_t time, QInterval value);
const char *qt_verdict(QtVerdict verdict);
uint32_t qt_find(const QIr *ir, const char *name);
QwStatus qt_window(QInterval initial, int64_t movement, QInterval endpoint, int64_t level, QtWindow *out);
QwStatus qt_predict(QWorld *w, uint32_t timeline, int64_t end, const QInterval *endpoint, QtPermit *out);
QwStatus qt_event(const QWorld *w, uint32_t observation, QtEvent *out);
QwStatus qt_announce(QWorld *w, uint32_t timeline, int64_t at, uint32_t rate);
QwStatus qt_latest(const QWorld *w, uint32_t timeline, QtPermit *out);
bool qt_valid(const QWorld *w, const QtPermit *permit);
QwStatus qt_advance(QWorld *w, const QtPermit *permit, int64_t until);
QwStatus qt_range(const QWorld *w, uint32_t timeline, QInterval *out, uint32_t *rate);

/* Records include unsampled scheduler boundaries. Corrections replace
 * endpoint evidence but leave the movement budget and clock intact. */
typedef struct {
    uint64_t index;
    int64_t time, movement;
    bool measured;
    QInterval value;
} QtRecord;
QwStatus qt_record(const QWorld *w, uint32_t id, uint64_t index, QtRecord *out);
QwStatus qt_correct(QWorld *w, uint32_t id, uint64_t index, const QInterval *replacement);
QwStatus qt_seal(QWorld *w, uint32_t id);
size_t qt_storage(const QWorld *w); /* owned timeline arrays, excluding the physical world */
uint64_t qt_records(const QWorld *w, uint32_t id);
#endif
