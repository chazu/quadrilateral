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

/* The command bit selects one of two laws. A map runs on entering
 * another mode, before its transition and without consuming a tick.
 * A clipped window may start at any legal dwell phase. */
typedef struct {
    const char *name;
    unsigned command, keep, allowed, dwell;
    bool recorded;
    uint8_t map[2][QP_STATES];
    uint32_t depth;
} QpSchedule;
QwStatus qp_schedule_bound(const QiRelation *r, const QpSchedule *s, uint32_t *depth);
QwStatus qp_schedule_image(const QiRelation *r, const QpSchedule *s, QpBits endpoint,
                           const QpBits *commands, size_t count, uint64_t *states);

typedef struct QiFidelity {
    uint32_t count, full, required, owner;
    QiRepresentation *items;
    uint32_t checks;
    QpSchedule *schedule;
    const char *fallback;
} QiFidelity;

QwStatus qp_certify(const QiRelation *r, unsigned keep, unsigned invariants, QpCertificate *out);
uint32_t qp_representation(const QiRelation *r, const char *name);
/* A manual projection change takes no physical time. A refused map
 * preserves the active model, evidence and published answers. */
QwStatus qp_switch(QpMonitor *m, const char *name, const QpFrame **out);
const QWorld *qp_world(const QpMonitor *m);
const QiRepresentation *qp_active(const QpMonitor *m);
#endif
