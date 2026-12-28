#ifndef QUAD_OBSERVE_H
#define QUAD_OBSERVE_H
#include "quad/ir.h"

/* Observations read a settled boundary. The program and its world must
 * outlive the queries. A missing row differs from unknown truth. */
typedef enum { QO_ABSENT, QO_TRUTH } QoKind;
typedef enum { QO_FALSE = 1, QO_TRUE = 2, QO_UNKNOWN = 3 } QoTruth;
typedef struct {
    QoKind kind;
    QoTruth truth;
} QoValue;

uint32_t qo_find(const QIr *ir, const char *name); /* QI_NONE if absent */
QwStatus qo_read(const QIr *ir, const QWorld *w, uint32_t index, QoValue *out);
void qo_format(QoValue value, char *out, size_t size);
#endif
