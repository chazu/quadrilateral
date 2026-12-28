#ifndef QUAD_OBSERVE_GUARD_H
#define QUAD_OBSERVE_GUARD_H
#include "quad/ir.h"

/* Compare a numerical result with all the projections that read it. */
typedef enum { QG_NONE, QG_EXACT, QG_QUANTA, QG_THRESHOLD } QgRequirement;
typedef struct {
    QgRequirement mode;
    int scale;
    int64_t threshold;
} QgProjection;
QgProjection qo_requirement(const QIr *ir, uint32_t cell);
QwAgreement qo_agreement(QgProjection g, QDecIv laws, QDecIv candidate);
QwStatus qw_guard_last(QWorld *w, const QIr *ir, const QnCell *rows, bool strict);
#endif
