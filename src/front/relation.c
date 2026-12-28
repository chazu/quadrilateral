#include "front/queries.h"
#include "quad/plan.h"
#include <stdio.h>

const char *qi_keep_string(QIr *ir, const char *text)
{
    size_t n = strlen(text) + 1;
    char *result = qf_alloc_raw(ir->mem, n);
    memcpy(result, text, n);
    return result;
}

bool qi_count(Front *f, const QfNode *node, const char *key, unsigned low, unsigned high,
              unsigned fallback, uint32_t *out)
{
    const QfNode *v = qi_field(f, node, key);
    if (!v || !(v->flags & NF_VALUE)) return false;
    if (v->lo == Q_NINF && v->hi == Q_INF) {
        *out = fallback;
        return fallback >= low && fallback <= high;
    }
    if (v->lo != v->hi || v->lo < low || v->lo > high) return false;
    *out = (uint32_t)v->lo;
    return true;
}

static uint32_t signal_cell(Front *f, QIr *ir, const InstInfo *in, const char *key)
{
    const char *path = qi_string(f, ir, in->node, key);
    uint32_t c = qi_cell_index(ir, path);
    if (c != QI_NONE && !ir->cells[c].inner && ir->cells[c].domain == QI_SET &&
        !strcmp(ir->enums[ir->cells[c].kind].name, "bool")) return c;
    qf_diag(f, true, in->decls.v[0]->loc, "%s.%s: expected a Boolean cell, got %s",
            in->name, key, path ? path : "an unspecified path");
    return QI_NONE;
}

bool qi_compile_relation(Front *f, QIr *ir, const InstInfo **order)
{
    QiRelation *r = NULL;
    const InstInfo *first = NULL;
    bool population = false;
    for (size_t i = 0; i < f->insts.n; i++) {
        const InstInfo *in = order[i];
        bool pop = qi_has_role(f,in,"quad.#Population"), reg = qi_has_role(f,in,"quad.#Register");
        bool cmd = qi_has_role(f,in,"quad.#Command"), sensor = qi_has_role(f,in,"quad.#Reading");
        if (!pop && !reg && !cmd && !sensor) continue;
        if (!r) {
            first = in;
            r = qf_alloc(ir->mem, sizeof *r);
            r->lanes = 1;
            r->history = 64;
            r->proof_budget = 256;
        }
        const QfNode *node = in->node;
        if (!qi_structural(f,in) || pop + reg + cmd + sensor != 1 || qi_has_role(f,in,"quad.#Observe")) goto bad;
        if (pop) {
            if (population || !qi_count(f,node,"lanes",1,QP_LANES,1,&r->lanes) ||
                !qi_count(f,node,"history",0,QP_HISTORY,64,&r->history) ||
                !qi_count(f,node,"edits",0,r->history,0,&r->edits) ||
                !qi_count(f,node,"proof",0,1024,256,&r->proof_budget)) goto bad;
            population = true;
            continue;
        }
        uint32_t c = signal_cell(f,ir,in,reg ? "before" : "path");
        if (c == QI_NONE) return false;
        if (!sensor) {
            for (unsigned j = 0; j < r->registers; j++) if (r->reg[j].before.cell == c) goto bad;
            for (unsigned j = 0; j < r->commands; j++) if (r->command[j].cell == c) goto bad;
        }
        const char *name = qi_keep_string(ir,in->name);
        const char *source = reg ? NULL : qi_string(f,ir,node,"source");
        QiSignal signal = {name,source ? source : name,c};
        if (reg) {
            if (r->registers == QP_REGISTERS) goto bad;
            uint32_t y = signal_cell(f,ir,in,"after");
            if (y == QI_NONE) return false;
            const QfNode *seed = qi_field(f,node,"initial");
            unsigned mask = !seed ? 0 : seed->type == f->tbool ? 3 :
                !strcmp(f->types.v[seed->type].name,"false") ? 1 :
                !strcmp(f->types.v[seed->type].name,"true") ? 2 : 0;
            if (!mask) goto bad;
            r->reg[r->registers++] = (QiRegister){signal,y,mask};
        } else if (cmd) {
            if (r->commands == QP_COMMANDS) goto bad;
            r->command[r->commands++] = signal;
        } else {
            if (r->readings == QP_SENSORS) goto bad;
            r->reading[r->readings++] = signal;
        }
        continue;
bad:
        qf_diag(f,true,in->decls.v[0]->loc,"%s: invalid evidence role, duplicate axis or finite profile limit",in->name);
        return false;
    }
    if (!r) return true;
    if (!r->registers) {
        qf_diag(f,true,first->decls.v[0]->loc,"a finite relation needs at least one #Register");
        return false;
    }
    for (unsigned x = 0; x < (1u << r->registers); x++) {
        bool allowed = true;
        for (unsigned j = 0; j < r->registers; j++)
            if (!(r->reg[j].initial & (1u << ((x >> j) & 1)))) allowed = false;
        if (allowed) r->prior |= UINT64_C(1) << x;
    }
    for (uint32_t i = 0; i < ir->nobservations; i++) {
        const QiObservation *q = &ir->observations[i];
        if (q->mode != QI_TRUTH || q->lifetime || q->by_model) continue;
        if (r->outputs == QP_FIELDS) {
            qf_diag(f,true,first->decls.v[0]->loc,"at most %d finite output bits",QP_FIELDS);
            return false;
        }
        r->field[r->outputs++] = i;
    }
    ir->relation = r;
    if (!qi_ground_relation(f,ir,first)) return false;
    qi_recovery(ir);
    qi_compose(ir);
    return true;
}

void qi_relation_text(Buf *b, const QIr *ir)
{
    const QiRelation *r = ir->relation;
    if (!r) return;
    qf_buf_printf(b,"population lanes=%u history=%u edits=%u proof=%u\n",r->lanes,r->history,r->edits,r->proof_budget);
    for (unsigned i = 0; i < r->registers; i++) {
        const QiRegister *v = &r->reg[i];
        qf_buf_printf(b,"register[%u] %s before=%s after=%s initial=%s\n",i,v->before.name,
            ir->cells[v->before.cell].path,ir->cells[v->after].path,
            v->initial == 1 ? "false" : v->initial == 2 ? "true" : "unknown");
    }
    for (unsigned i = 0; i < r->commands; i++)
        qf_buf_printf(b,"command[%u] %s before=%s source=%s\n",i,r->command[i].name,
                      ir->cells[r->command[i].cell].path,r->command[i].source);
    for (unsigned i = 0; i < r->readings; i++)
        qf_buf_printf(b,"reading[%u] %s after=%s source=%s\n",i,r->reading[i].name,
                      ir->cells[r->reading[i].cell].path,r->reading[i].source);
    for (unsigned i = 0; i < r->outputs; i++)
        qf_buf_printf(b,"answer[%u] %s\n",i,ir->observations[r->field[i]].name);
    qf_buf_printf(b,"joint rows=%llu %s %s search=%llu\n",(unsigned long long)r->rows,
                  r->total ? "total" : "partial", r->deterministic ? "functional" : "branching",
                  (unsigned long long)r->search_nodes);
    qi_recovery_text(b,ir);
    qi_composition_text(b,ir);
    qi_authority_text(b,ir);
    qi_fidelity_text(b,ir);
}
