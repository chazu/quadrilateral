#include "front/queries.h"
#include "observe/finite.h"

static void format_signal(Buf *b, QpBits bits, unsigned width)
{
    if (bits.known==(1u<<width)-1) qf_buf_printf(b,"%u",bits.value);
    else if (bits.known) qf_buf_printf(b,"%u/%u",bits.value,bits.known);
    else qf_buf_putc(b,'?');
}

static uint64_t path(Buf *b, const QiRelation *r, const char *label, uint64_t start, QpWord word)
{
    if (label) qf_buf_puts(b,label);
    for (uint32_t i=0; i<word.count; i++) {
        QpEvidence e=word.events[i];
        if (label) {
            qf_buf_putc(b,' ');
            format_signal(b,e.command,r->commands);
            if (r->readings) {
                qf_buf_putc(b,':');
                format_signal(b,e.reading,r->readings);
            }
        }
        start=qp_image(r,start,e,NULL);
    }
    if (label) {
        if (!word.count) qf_buf_puts(b," (empty)");
        qf_buf_putc(b,'\n');
    }
    return start;
}

char *qp_explain(const QIr *ir, unsigned fields)
{
    const QiRelation *r=ir ? ir->relation : NULL;
    if (!r || (fields&~qp_fields(r))) return NULL;
    Buf text={0};
    unsigned required=qp_required(r,fields);
    qf_buf_puts(&text,"request");
    for (unsigned i=0; i<r->outputs; i++) if (fields&(1u<<i))
        qf_buf_printf(&text," %s",ir->observations[r->field[i]].name);
    qf_buf_puts(&text,"\ncauses");
    for (unsigned i=0; i<r->registers; i++) if (required&(1u<<i))
        qf_buf_printf(&text," %s",ir->cells[r->reg[i].before.cell].path);
    if (!required) qf_buf_puts(&text," constant");
    qf_buf_putc(&text,'\n');
    qi_ports_text(&text,ir);
    qi_word_text(&text,ir);
    qi_affine_text(&text,ir);
    qi_relation_text(&text,ir);
    const char *serial=qp_serial_reason(ir);
    if (serial) qf_buf_printf(&text,"serial: %s\n",serial);
    else qf_buf_puts(&text,"parallel: disjoint lanes, keep feedback and shared witnesses together\n"
                            "barrier: validate all lanes, then merge global rules and advance one clock\n");
    const QpRecovery *p=&r->recovery;
    qf_buf_puts(&text,"complete suffix for this projection: ");
    if (p->fields[fields]==QP_PERSISTENT) qf_buf_puts(&text,"persistent\n");
    else if (p->fields[fields]==QP_UNKNOWN) qf_buf_puts(&text,"unproved\n");
    else qf_buf_printf(&text,"%u\n",p->fields[fields]);
    const char *reason=!p->observer ? "proof unavailable or budget exhausted" :
        p->predictive==QP_PERSISTENT ? "persistent observable difference" :
        r->history<p->predictive ? "insufficient history" :
        r->edits ? "editable prefix needs a checkpoint" : NULL;
    qf_buf_printf(&text,"deferred %s%s\n",reason ? "unavailable: " : "eligible",reason ? reason : "");
    if (!reason) qf_buf_printf(&text,"predictive replay reserve=%llu visits\n",(unsigned long long)qp_reserve(r));
    if (p->observer) qf_buf_puts(&text,
        "assumptions: common complete suffix or full retained prefix, including the declared prior\n"
        "policy: price the requested lanes and restoration separately from eligibility\n");
    const QpWitness *w=p->witness;
    if (w) {
        qf_buf_puts(&text,"counterexample for predictive replay\n");
        uint64_t a=path(&text,r,"left",r->prior,w->left);
        uint64_t b=path(&text,r,"right",r->prior,w->right);
        a=path(&text,r,w->repeat ? "repeat" : "common",a,w->common);
        b=path(&text,r,NULL,b,w->common);
        a=path(&text,r,"probe",a,w->probe);
        b=path(&text,r,NULL,b,w->probe);
        qf_buf_printf(&text,"joint result masks %llx %llx (zero means refusal)\n",
                      (unsigned long long)qp_answers(r,a,qp_fields(r)),
                      (unsigned long long)qp_answers(r,b,qp_fields(r)));
    }
    return text.s;
}
