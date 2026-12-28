#include "front/queries.h"
#include "quad/word.h"

static const char *connect(Front *f, QIr *ir, const InstInfo *in, QiBridge *b)
{
    const QiRelation *r=ir->relation;
    const char *from=qi_string(f,ir,in->node,"from"), *to=qi_string(f,ir,in->node,"to");
    const char *timing=qi_string(f,ir,in->node,"timing"), *rights=qi_string(f,ir,in->node,"rights");
    const char *kind=qi_string(f,ir,in->node,"kind");
    uint32_t id=qo_find(ir,from);
    if (!r || !qi_structural(f,in) || id==QI_NONE || !to) return "expected a declared predicate and command";
    const QiObservation *q=ir->observations+id;
    for (unsigned j=0; j<r->outputs; j++) if (r->field[j]==id)
        return "coupled cycle from a finite answer to its own command";
    if (q->mode!=QI_AT_LEAST || q->lifetime || q->by_model || ir->cells[q->cell].model!=QI_NONE)
        return "expected a stable at_least predicate on an interval";
    if (!kind || strcmp(ir->kinds[q->quantity].name,kind)) return "incompatible quantity kind";
    if (!timing || strcmp(timing,"before")) return "expected timing before the transition";
    if (!rights || strcmp(rights,"observe")) return "evidence cannot grant choice rights";
    unsigned j=0;
    while (j<r->commands && strcmp(to,r->command[j].name)) j++;
    if (j==r->commands) return "destination must be a finite command";
    if (b->owned&(1u<<j)) return "multiple producers for one command";
    for (unsigned k=0; k<b->count; k++) {
        const QiObservation *other=ir->observations+b->port[k].observation;
        if (q->cell==other->cell) continue;
        for (unsigned u=0; u<q->ndependencies; u++) for (unsigned v=0; v<other->ndependencies; v++)
            if (q->dependencies[u]==other->dependencies[v])
                return "dependent intervals require a joint predicate proof";
    }
    b->owned|=1u<<j;
    b->port[b->count++]=(QiEvidencePort){qi_keep_string(ir,in->name),id,j};
    return NULL;
}

bool qi_compile_ports(Front *f, QIr *ir, const InstInfo **order)
{
    QiBridge bridge={0};
    const QiRelation *r=ir->relation;
    for (size_t i=0; i<f->insts.n; i++) {
        const InstInfo *in=order[i];
        if (!qi_has_role(f,in,"quad.#EvidencePort")) continue;
        const char *why=connect(f,ir,in,&bridge);
        if (why) {
            qf_diag(f,true,in->decls.v[0]->loc,"%s: %s",in->name,why);
            return false;
        }
    }
    bool mixed=bridge.count || (ir->word && (ir->nphens || ir->ntimelines || ir->nlifetimes)) ||
               (ir->affine && (ir->nphens>1 || ir->nobservations || ir->ntimelines || r));
    if (!mixed) return true;
    const char *why=NULL;
    if (r && (r->authority || r->fidelity)) why="the mixed reader cannot take authority or control a finite model";
    else if (r && (r->lanes!=1 || r->edits)) why="a mixed boundary needs one append-only finite consumer";
    if (ir->affine) {
        uint32_t p=ir->affine->owner;
        for (unsigned i=0; i<ir->nobservations; i++) {
            uint32_t c=ir->observations[i].cell;
            if (c!=QI_NONE && ir->cells[c].phen==p) why="use the symbolic target for an affine observation";
        }
        if (r) {
            for (unsigned j=0; j<r->registers; j++)
                if (ir->cells[r->reg[j].before.cell].phen==p || ir->cells[r->reg[j].after].phen==p)
                    why="overlapping finite and affine state";
            for (unsigned j=0; j<r->commands; j++) if (ir->cells[r->command[j].cell].phen==p)
                why="overlapping finite and affine command";
            for (unsigned j=0; j<r->readings; j++) if (ir->cells[r->reading[j].cell].phen==p)
                why="overlapping finite and affine sensor";
        }
    }
    if (why) { qf_diag(f,true,order[0]->decls.v[0]->loc,"%s",why); return false; }
    ir->bridge=qf_alloc(ir->mem,sizeof bridge);
    *ir->bridge=bridge;
    return true;
}

void qi_ports_text(Buf *out, const QIr *ir)
{
    if (!ir->bridge) return;
    qf_buf_puts(out,"mixed boundary: settle inputs, sample predicates, advance, publish once\n");
    for (unsigned i=0; i<ir->bridge->count; i++) {
        const QiEvidencePort *port=ir->bridge->port+i;
        const QiObservation *q=ir->observations+port->observation;
        qf_buf_printf(out,"evidence %s %s(%s) -> %s timing=before rights=observe\n",port->name,
                      q->name,ir->kinds[q->quantity].name,ir->relation->command[port->command].name);
    }
}
