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
typedef struct { uint32_t left, right, result; } QiMatch;
typedef enum { QREL_COUNT, QREL_PRESENT, QREL_CLOSURE, QREL_NEXT } QiRuleMode;
typedef struct { uint32_t *begin, *terms; } QiMatchIndex;
typedef struct {
    const char *name;
    QiRuleMode mode;
    uint32_t input, length;
    QiMatch *terms;
    QiMatchIndex left, right, result;
    bool indexed;
    uint8_t equal_left, equal_right, project_source, project_target;
} QiRule;

typedef struct {
    const char *name;
    uint32_t table, key, cell;
} QiEntailment;
typedef struct QiRelations {
    uint32_t size, keys, nfacts, tables;
    const char **names;
    QiFact *facts;
    uint32_t entails;
    QiEntailment *tells;
    uint32_t *order;        /* same-boundary topological order */
    QiRule *rules; /* table 1 is rules[0] */
} QiRelations;

typedef struct {
    uint32_t table, key;
    int64_t delta;
} QrelChange;

typedef struct {
    uint32_t count;
    const QrelChange *changes;
    uint64_t step, probes, invalidated, rederived;
    unsigned indexed, scans;
} QrelFrame;

uint32_t qrel_key(const QiRelations *schema, const char *source, const char *target);
uint32_t qrel_find(const QiRelations *schema, const char *name);
const char *qrel_table(const QiRelations *schema, uint32_t table);

/* An explicit bag of supports for the same compiled rule program.
 * Edits must address the base table. Consolidate the entire input batch
 * before checking the new support. A failed update preserves the view. */
typedef struct QrelStore QrelStore;
typedef enum { QREL_AUTO, QREL_SCAN, QREL_INDEX } QrelMethod;
QwStatus qrel_method(QrelStore *s, QrelMethod method);
size_t qrel_index_bytes(const QiRelations *s);
/* Evaluate one immediate output against a supplied base bag, without
 * materializing any result table. Input has schema->keys entries. */
QwStatus qrel_point(const QiRelations *schema, uint32_t table, uint32_t key,
                    const int64_t *input, int64_t *out, uint64_t *probes);
QrelStore *qrel_new(const QiRelations *schema);
void qrel_free(QrelStore *s);
size_t qrel_bytes(const QrelStore *s);
int64_t qrel_support(const QrelStore *s, uint32_t table, uint32_t key);
QwStatus qrel_revise(QrelStore *s, const QrelChange *edits, uint32_t n,
                     bool advance, const QrelFrame **out);
#endif
