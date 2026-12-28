#ifndef QUAD_TIME_INTERNAL_H
#define QUAD_TIME_INTERNAL_H
#include "quad/time.h"

typedef struct QtSchedule QtSchedule;
QwStatus qw_install_schedule(QWorld *w, const QIr *ir);
QtSchedule *qw_schedule(const QWorld *w);
QtSchedule *qt_new(const QIr *ir);
void qt_free(QtSchedule *s);
void qt_invalidate(QWorld *w);
QwStatus qt_boundary(QWorld *w, int64_t *until);
void qt_arrive(QWorld *w);
QwStatus qw_kernel_limit(QWorld *w, QtLimit *limit);
void qt_save(const QtSchedule *s, void (*put)(void *,uint64_t), void *ctx, bool delivery);
QtSchedule *qt_restore(const QtSchedule *program, uint64_t (*get)(void *), void *ctx, int64_t now);
#endif
