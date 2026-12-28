#ifndef QUAD_FEEDBACK_H
#define QUAD_FEEDBACK_H
#include "quad/relation.h"
typedef struct QrelFeedback QrelFeedback;
QwStatus qw_add_feedback(QWorld *w, const QIr *ir);
QwStatus qrel_feedback_new(QWorld *w, const QIr *ir, QrelFeedback **out);
void qrel_feedback_free(QrelFeedback *ctx);
QwStatus qrel_feedback_status(const QrelFeedback *ctx);
#endif
