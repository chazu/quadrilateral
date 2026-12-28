#ifndef QUAD_FIDELITY_H
#define QUAD_FIDELITY_H
#include "quad/plan.h"

/* Every representation projects one declared detailed law. A change of
 * physical law requires a separate schedule proof. Register and field
 * masks use the bit positions printed by quad ir. */
typedef struct {
    unsigned keep, width, fields;
    uint32_t depth;
    const char *refused;
    unsigned left, right, command;
} QpCertificate;

typedef struct {
    const char *name, *model;
    uint32_t cost, guard;
    QpCertificate proof;
    uint32_t cells[QP_REGISTERS];
} QiRepresentation;

typedef struct QiFidelity {
    uint32_t count, full, required, owner;
    QiRepresentation *items;
    const char *fallback;
} QiFidelity;

QwStatus qp_certify(const QiRelation *r, unsigned keep, unsigned invariants, QpCertificate *out);
uint32_t qp_representation(const QiRelation *r, const char *name);
#endif
