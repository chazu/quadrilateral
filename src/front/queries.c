#include "front/queries.h"
#include <stdio.h>

const char qi_query_prelude[] =
    "package quad\n"
    "#Observe: {path: text}\n";

bool qi_has_role(Front *f, const InstInfo *in, const char *type)
{
    uint32_t t = type_lookup(f, qf_sym(f, type));
    return t != QF_BOTTOM && is_subtype(f, in->node->type, t);
}

bool qi_structural(Front *f, const InstInfo *in)
{
    QfRecUses uses = { 0 };
    qf_records(f, in->node, &in->ariths, &uses);
    bool ok = !uses.n;
    qf_records_free(&uses);
    return ok;
}

const QfNode *qi_field(Front *f, const QfNode *node, const char *name)
{
    uint32_t field = feat_resolve(f, qf_sym(f, name), node->type, NULL, NULL);
    return field == QF_BOTTOM ? NULL : node_arc(node, field);
}

/* The IR outlives the unifier. Reject embedded zeros instead of binding
 * a prefix of a different author-visible name. */
const char *qi_string(Front *f, QIr *ir, const QfNode *node, const char *name)
{
    const QfNode *v = qi_field(f, node, name);
    if (!v || f->types.v[v->type].kind != TK_TEXT || !(v->flags & NF_VALUE) || v->lo != v->hi) return NULL;
    Buf b = { 0 };
    qf_string_decode((Sym)(intptr_t)v->lo, &b);
    char *s = NULL;
    if (b.len && !memchr(b.s, 0, b.len)) {
        s = qf_alloc_raw(ir->mem, b.len + 1);
        memcpy(s, b.s, b.len + 1);
    }
    qf_buf_free(&b);
    return s;
}

uint32_t qi_cell_index(const QIr *ir, const char *path)
{
    if (!path) return QI_NONE;
    for (uint32_t i = 0; i < ir->ncells; i++)
        if (!strcmp(ir->cells[i].path, path)) return i;
    for (uint32_t i = 0; i < ir->naliases; i++)
        if (!strcmp(ir->aliases[i].path, path)) return ir->aliases[i].cell;
    return QI_NONE;
}

static int compare_name(const void *a, const void *b)
{
    const QiObservation *x = a, *y = b;
    return strcmp(x->name, y->name);
}

bool qi_compile_queries(Front *f, QIr *ir)
{
    size_t n = 0;
    for (size_t i = 0; i < f->insts.n; i++)
        if (qi_has_role(f, &f->insts.v[i], "quad.#Observe")) n++;
    if (!n) return true;
    ir->observations = qf_alloc(ir->mem, n * sizeof *ir->observations);
    for (size_t i = 0; i < f->insts.n; i++) {
        const InstInfo *in = &f->insts.v[i];
        if (!qi_has_role(f, in, "quad.#Observe")) continue;
        const char *path = qi_string(f, ir, in->node, "path");
        uint32_t c = qi_cell_index(ir, path);
        Loc loc = in->decls.v[0]->loc;
        if (!qi_structural(f, in)) {
            qf_diag(f, true, loc, "%s: an observation cannot discard an equation", in->name);
            continue;
        }
        if (c == QI_NONE || ir->cells[c].inner) {
            qf_diag(f, true, loc, "%s: unknown observation path %s", in->name, path ? path : "(missing)");
            continue;
        }
        if (ir->cells[c].domain != QI_SET || strcmp(ir->enums[ir->cells[c].kind].name, "bool")) {
            qf_diag(f, true, loc, "%s: %s must have type bool", in->name, path);
            continue;
        }
        char *name = qf_alloc_raw(ir->mem, strlen(in->name) + 1);
        strcpy(name, in->name);
        ir->observations[ir->nobservations++] = (QiObservation){ name, path, QI_TRUTH, c };
    }
    qsort(ir->observations, ir->nobservations, sizeof *ir->observations, compare_name);
    return !f->nerrors;
}
