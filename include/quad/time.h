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
    uint32_t rate, history;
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
#endif
