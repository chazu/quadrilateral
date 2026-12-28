#ifndef QUAD_TIME_INTERNAL_H
#define QUAD_TIME_INTERNAL_H
#include "quad/time.h"

typedef struct QtSchedule QtSchedule;
QwStatus qw_install_schedule(QWorld *w, const QIr *ir);
QtSchedule *qw_schedule(const QWorld *w);
QtSchedule *qt_new(const QIr *ir);
void qt_free(QtSchedule *s);
#endif
