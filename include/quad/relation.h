#ifndef QUAD_RELATION_H
#define QUAD_RELATION_H
#include "quad/ir.h"

/* Row zero through n*n-1 are ordered pairs of interned participant
 * names. The same name denotes the same participant at every boundary. */
#define QREL_BASE 0u
typedef struct {
    const char *name;
    uint32_t observation, key;
    uint32_t field; /* finite projection bit or QI_NONE for a world read */
} QiFact;
typedef struct QiRelations {
    uint32_t size, keys, nfacts, tables;
    const char **names;
    QiFact *facts;
} QiRelations;

typedef struct {
    uint32_t table, key;
    int64_t delta;
} QrelChange;

typedef struct {
    uint32_t count;
    const QrelChange *changes;
    uint64_t probes;
} QrelFrame;

uint32_t qrel_key(const QiRelations *schema, const char *source, const char *target);
const char *qrel_table(const QiRelations *schema, uint32_t table);
#endif
