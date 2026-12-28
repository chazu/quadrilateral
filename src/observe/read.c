#include "quad/observe.h"
#include <stdio.h>
#include <inttypes.h>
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

static uint32_t selected_model(const QIr *ir, const QWorld *w, uint32_t owner)
{
    const QiPhen *p = &ir->phens[owner];
    const char *s = qw_active_model(w, owner);
    if (s) for (uint32_t i = 0; i < p->nmodels; i++)
        if (!strcmp(p->models[i], s)) return i;
    return QI_NONE;
}

QwStatus qo_read(const QIr *ir, const QWorld *w, uint32_t index, QoValue *out)
{
    if (!ir || !w || !out || index >= ir->nobservations) return QW_ENAME;
    const QiObservation *v = &ir->observations[index];
    *out = (QoValue){0};
    if (v->lifetime) {
        QwPhen id;
        if (qw_find_phenomenon(w, v->lifetime, &id) != QW_OK) return QW_ENAME;
        if (!qw_alive(w, id)) return QW_OK;
        out->lifetime = qw_lifetime(w, id);
    }
    if (v->mode == QI_CROSSING) {
        out->kind=QO_EVENT;
        return qt_event(w,index,&out->event);
    }
    if (v->mode == QI_FORECAST) {
        QwStatus st = qw_forecast(w, v->owner, &out->forecast);
        if (st == QW_EINAPPLICABLE) { *out = (QoValue){0}; return QW_OK; }
        out->kind = QO_FORECAST;
        return st;
    }
    if (v->mode == QI_ALIVE) {
        out->kind = QO_TRUTH;
        out->truth = qw_alive(w, v->owner) ? QO_TRUE : QO_FALSE;
        out->lifetime = qw_lifetime(w, v->owner);
        return QW_OK;
    }
    uint32_t choice = v->owner == QI_NONE ? QI_NONE : selected_model(ir, w, v->owner);
    if (v->mode == QI_MODEL_NAME || v->mode == QI_BINDING) {
        const QiPort *port = v->mode == QI_BINDING ? &ir->ports[v->port] : NULL;
        out->kind = QO_NAME;
        if (port && port->state != QI_PORT_MODEL) out->name = v->binding;
        else if (choice == QI_NONE) return QW_ENAME;
        else out->name = port ? port->targets[choice] : ir->phens[v->owner].models[choice];
        return QW_OK;
    }
    if (v->by_model && choice == QI_NONE) return QW_ENAME;
    const QiCell *cell = &ir->cells[v->by_model ? v->by_model[choice] : v->cell];
    if (cell->model != QI_NONE && selected_model(ir, w, cell->phen) != cell->model) {
        *out = (QoValue){0};
        return QW_OK;
    }
    QnCell id = (QnCell)(cell - ir->cells);
    if (v->quantity != QI_NONE) {
        const QiKind *k = &ir->kinds[v->quantity];
        const QNet *net = qw_network(w);
        if (v->mode == QI_QUANTA) {
            out->unit = k;
            out->kind = QO_QUANTA;
            out->quanta = qn_get(net, id);
        } else if (v->mode == QI_DECIMAL) {
            out->unit = k;
            out->kind = QO_DECIMAL;
            out->decimal = qn_get_dec(net, id);
        } else if (cell->domain == QI_INTERVAL) {
            QInterval a = qn_get(net, id);
            out->kind = QO_TRUTH;
            out->truth = a.lo >= v->threshold ? QO_TRUE : a.hi < v->threshold ? QO_FALSE : QO_UNKNOWN;
        } else {
            /* ceil is the first representable value at or above the
             * declared quantum, including a 19-digit threshold. */
            QDec ceil = qd_of_fixed(qi_point(v->threshold), k->scale).hi;
            QDecIv a = qn_get_dec(net, id);
            out->kind = QO_TRUTH;
            out->truth = qd_cmp(a.lo, ceil) >= 0 ? QO_TRUE : qd_cmp(a.hi, ceil) < 0 ? QO_FALSE : QO_UNKNOWN;
        }
        return QW_OK;
    }
    uint64_t mask = qn_get_set(qw_network(w), id);
    if (!mask || mask > 3) return QW_ETYPE;
    out->kind = QO_TRUTH;
    out->truth = (QoTruth)mask;
    return QW_OK;
}

void qo_format(QoValue value, char *out, size_t size)
{
    const char *text = value.kind == QO_ABSENT ? "absent" :
        value.kind == QO_NAME ? value.name :
        value.truth == QO_FALSE ? "false" : value.truth == QO_TRUE ? "true" : "unknown";
    char formatted[256];
    if (value.kind == QO_EVENT) {
        QtEvent e=value.event;
        snprintf(formatted,sizeof formatted,"%s %s revision=%" PRIu64 " end=%" PRId64 " safe=%" PRId64,
                 e.tentative ? "tentative" : e.sealed ? "sealed" : "history",qt_verdict(e.hit.verdict),
                 e.permit.revision,e.permit.end,e.permit.safe);
        if (e.tentative && e.hit.verdict>=QT_POSSIBLE) {
            size_t n=strlen(formatted);
            snprintf(formatted+n,sizeof formatted-n," first=%" PRId64 "+[%" PRId64 "/%u,%" PRId64 "/%u]",
                     e.permit.start,e.hit.earliest,e.divisor,e.hit.latest,e.divisor);
        }
        text=formatted;
    } else if (value.kind == QO_FORECAST) {
        QwForecast f=value.forecast;
        char event[64]="none";
        if (f.window.event_lo != QK_NO_TIME)
            snprintf(event,sizeof event,"[%" PRId64 ",%" PRId64 "]",f.window.event_lo,f.window.event_hi);
        snprintf(formatted,sizeof formatted,"tentative revision=%" PRIu64 " issued=%" PRId64
                 " horizon=%" PRId64 " event=%s assumptions=%zu",
                 f.revision,f.issued,f.window.horizon,event,f.assumptions);
        text=formatted;
    } else if (value.kind == QO_QUANTA) {
        snprintf(formatted, sizeof formatted, "[%" PRId64 ",%" PRId64 "] %s", value.quanta.lo, value.quanta.hi, value.unit->name);
        text = formatted;
    } else if (value.kind == QO_DECIMAL) {
        char num[192];
        qd_format_interval(value.decimal, num, sizeof num);
        const char *unit = qi_unit(value.unit->dimension);
        snprintf(formatted, sizeof formatted, "%s%s%s", num, *unit ? " " : "", unit);
        text = formatted;
    }
    if (value.lifetime) snprintf(out, size, "%s lifetime=%llu", text, (unsigned long long)value.lifetime);
    else snprintf(out, size, "%s", text);
}
