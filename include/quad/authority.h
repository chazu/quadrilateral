#ifndef QUAD_AUTHORITY_H
#define QUAD_AUTHORITY_H
#include "quad/plan.h"

typedef struct QiAuthority {
    const char *name;
    uint32_t allowed;         /* mask of permitted commands */
    uint64_t winning;
    uint8_t removed[QP_STATES], defeating[QP_STATES];
    uint8_t choice[QP_STATES][QP_INPUTS];
} QiAuthority;

/* Full-state observation. The environment acts before the owner chooses
 * a whole successor. A nonwinning state carries a counterstrategy. */
QwStatus qa_strategy(const QiRelation *law, uint32_t allowed, QiAuthority *out);
QwStatus qa_choose(const QiRelation *law, unsigned state, unsigned command,
                   uint64_t *legal, unsigned *choice);
#endif
