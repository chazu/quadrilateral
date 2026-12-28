#include "front/queries.h"
#include "quad/plan.h"
#include <stdio.h>

/* The dictionary comes from the program. A participant and an alias
 * with the same resolved name share their key, independent of order. */
static int by_text(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

bool qi_compile_facts(Front *f, QIr *ir, const InstInfo **order)
{
    size_t n=0;
    for (size_t i=0; i<f->insts.n; i++) n+=qi_has_role(f,order[i],"quad.#Fact");
    if (!n) return true;
    QiRelations *s=qf_alloc(ir->mem,sizeof *s);
    s->tables=1;
    s->names=qf_alloc(ir->mem,2*n*sizeof *s->names);
    s->facts=qf_alloc(ir->mem,n*sizeof *s->facts);
    uint32_t used=0;
    for (size_t i=0; i<f->insts.n; i++) {
        const InstInfo *in=order[i];
        if (!qi_has_role(f,in,"quad.#Fact")) continue;
        const char *key=qi_string(f,ir,in->node,"field");
        uint32_t v=qo_find(ir,key);
        const QfNode *row=qi_field(f,in->node,"row");
        const char *a=row ? qi_string(f,ir,row,"source") : NULL;
        const char *b=row ? qi_string(f,ir,row,"target") : NULL;
        if (!a || !b || !qi_structural(f,in) || v==QI_NONE ||
            (ir->observations[v].mode!=QI_TRUTH && ir->observations[v].mode!=QI_AT_LEAST &&
             ir->observations[v].mode!=QI_ALIVE)) {
            qf_diag(f,true,in->decls.v[0]->loc,"%s: a fact requires a truth observation and two ground names",in->name);
            return false;
        }
        uint32_t field=QI_NONE;
        if (ir->relation) for (uint32_t j=0; j<ir->relation->outputs; j++)
            if (ir->relation->field[j]==v) field=j;
        s->facts[s->nfacts++]=(QiFact){qi_keep_string(ir,in->name),v,QI_NONE,field};
        s->names[used++]=a;
        s->names[used++]=b;
    }
    const char **sorted=qf_xcalloc(used,sizeof *sorted);
    memcpy(sorted,s->names,used*sizeof *sorted);
    qsort(sorted,used,sizeof *sorted,by_text);
    const char **original=s->names;
    s->names=qf_alloc(ir->mem,used*sizeof *s->names);
    for (uint32_t j=0; j<used; j++) if (!j || strcmp(sorted[j],sorted[j-1])) s->names[s->size++]=sorted[j];
    free(sorted);
    if (s->size>256) {
        qf_diag(f,true,order[0]->decls.v[0]->loc,"relation dictionary exceeds 256 distinct names");
        return false;
    }
    s->keys=s->size*s->size;
    for (unsigned j=0; j<s->nfacts; j++) s->facts[j].key=qrel_key(s,original[2*j],original[2*j+1]);
    ir->relations=s;
    if (ir->relation) ir->relation->relations=s;
    return true;
}

void qi_facts_text(Buf *b, const QIr *ir)
{
    const QiRelations *s=ir->relations;
    if (!s) return;
    for (uint32_t i=0; i<s->nfacts; i++) {
        const QiFact *q=s->facts+i;
        qf_buf_printf(b,"fact %s from %s: %s -> %s\n",q->name,ir->observations[q->observation].name,
                      s->names[q->key/s->size],s->names[q->key%s->size]);
    }
    static const char *const mode[]={"count","presence","closure","previous-boundary"};
    for (uint32_t i=1; i<s->tables; i++) {
        const QiRule *r=s->rules+i-1;
        qf_buf_printf(b,"relation %s %s input=%s matches=%u\n",r->name,mode[r->mode],
                      qrel_table(s,r->input),r->length);
        if (r->indexed) qf_buf_printf(b,"  index equality %u=%u project %u,%u\n",
            r->equal_left,r->equal_right,r->project_source,r->project_target);
        else qf_buf_puts(b,"  full typed matcher\n");
    }
    for (unsigned i=0; i<s->entails; i++) {
        const QiEntailment *q=s->tells+i;
        qf_buf_printf(b,"entail %s: %s(%s,%s) narrows %s to true\n",q->name,qrel_table(s,q->table),
                      s->names[q->key/s->size],s->names[q->key%s->size],ir->cells[q->cell].path);
    }
}

bool qi_feedback(Front *f, QIr *ir, const InstInfo **order)
{
    QiRelations *s=ir->relations;
    for (size_t j=0; j<f->insts.n; j++) {
        const InstInfo *in=order[j];
        if (!qi_has_role(f,in,"quad.#Entail")) continue;
        if (!s || !qi_structural(f,in)) goto bad;
        if (!s->tells) s->tells=qf_alloc(ir->mem,f->insts.n*sizeof *s->tells);
        const QfNode *arc=qi_field(f,in->node,"row");
        if (!arc) goto bad;
        uint32_t key=qrel_key(s,qi_string(f,ir,arc,"source"),qi_string(f,ir,arc,"target"));
        uint32_t table=qrel_find(s,qi_string(f,ir,in->node,"from"));
        uint32_t cell=qi_cell_index(ir,qi_string(f,ir,in->node,"path"));
        if (key==QI_NONE || table==QI_NONE || cell==QI_NONE) goto bad;
        const QiCell *c=&ir->cells[cell];
        if (c->domain!=QI_SET || strcmp(ir->enums[c->kind].name,"bool") || c->inner || c->model!=QI_NONE) goto bad;
        for (uint32_t t=table; t; t=s->rules[t-1].input) {
            QiRuleMode mode=s->rules[t-1].mode;
            if (mode!=QREL_PRESENT && mode!=QREL_CLOSURE) goto bad;
        }
        /* Do not permit a static transition projection to bypass a
         * current-epoch obligation. */
        if (ir->relation) goto bad;
        s->tells[s->entails++]=(QiEntailment){qi_keep_string(ir,in->name),table,key,cell};
        continue;
bad:
        qf_diag(f,true,in->decls.v[0]->loc,"%s: feedback requires a positive current rule and a world Boolean",in->name);
        return false;
    }
    return true;
}
