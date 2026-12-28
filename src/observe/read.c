#include "quad/observe.h"
#include <stdio.h>
#include <string.h>

uint32_t qo_find(const QIr *ir, const char *name)
{
    if (!ir || !name) return QI_NONE;
    uint32_t a = 0, b = ir->nobservations;
    while (a < b) {
        uint32_t m = a + (b - a) / 2;
        int order = strcmp(ir->observations[m].name, name);
        if (order == 0) return m;
        if (order < 0) a = m + 1;
        else b = m;
    }
    return QI_NONE;
}

QwStatus qo_read(const QIr *ir, const QWorld *w, uint32_t index, QoValue *out)
{
    if (!ir || !w || !out || index >= ir->nobservations) return QW_ENAME;
    const QiObservation *v = &ir->observations[index];
    uint64_t mask = qw_get_set(w, ir->cells[v->cell].path);
    if (!mask || mask > 3) return QW_ETYPE;
    *out = (QoValue){ .kind = QO_TRUTH, .truth = (QoTruth)mask };
    return QW_OK;
}

void qo_format(QoValue value, char *out, size_t size)
{
    snprintf(out, size, "%s", value.kind == QO_ABSENT ? "absent" :
             value.truth == QO_FALSE ? "false" : value.truth == QO_TRUE ? "true" : "unknown");
}
