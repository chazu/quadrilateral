#include "observe/guard.h"

/* A direct reader can tolerate widening only if its own projection
 * agrees. Transitive consumers can distinguish the entire output. */
QgProjection qo_requirement(const QIr *ir, uint32_t cell)
{
    QgProjection g = { 0 };
    for (uint32_t i = 0; i < ir->nobservations; i++) {
        const QiObservation *v = &ir->observations[i];
        bool uses = false;
        for (uint32_t j = 0; j < v->ndependencies; j++) uses |= v->dependencies[j] == cell;
        if (!uses) continue;
        QgRequirement need = QG_EXACT;
        if (v->cell == cell && !v->by_model && v->mode == QI_AT_LEAST) need = QG_THRESHOLD;
        if (v->cell == cell && !v->by_model && v->mode == QI_QUANTA) need = QG_QUANTA;
        if (g.mode != QG_NONE && (g.mode != need || (need == QG_THRESHOLD && v->threshold != g.threshold)))
            need = QG_EXACT;
        g.mode = need;
        g.threshold = v->threshold;
        g.scale = ir->kinds[ir->cells[cell].kind].scale;
    }
    return g;
}

static int verdict(QDecIv v, QDec cut)
{
    return qd_cmp(v.lo, cut) >= 0 ? 1 : qd_cmp(v.hi, cut) < 0 ? -1 : 0;
}

QwAgreement qo_agreement(QgProjection g, QDecIv laws, QDecIv candidate)
{
    if (!qd_iv_valid(candidate) || qd_cmp(candidate.lo, laws.lo) > 0 || qd_cmp(candidate.hi, laws.hi) < 0)
        return QW_MISSES_VALUES;
    if (qd_iv_eq(candidate, laws)) return QW_EQUAL_RANGE;
    if (g.mode == QG_QUANTA) {
        QInterval a = qd_to_fixed(laws, g.scale), b = qd_to_fixed(candidate, g.scale);
        if (a.lo == b.lo && a.hi == b.hi) return QW_EQUAL_PROJECTION;
    }
    if (g.mode == QG_THRESHOLD) {
        QDec cut = qd_of_fixed(qi_point(g.threshold), g.scale).hi;
        if (verdict(laws, cut) == verdict(candidate, cut)) return QW_EQUAL_PROJECTION;
    }
    return QW_CHANGED_PROJECTION;
}
