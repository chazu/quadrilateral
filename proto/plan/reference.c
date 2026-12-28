#include "reference.h"
#include "relate.h"

/* Ground the real propagator network independently of the projected
 * tables. The reference keeps all feasible states of every lane. */
struct Reference {
    const Model *m;
    RelationState *derived;
    uint64_t post[STATES][COMMANDS], value[STATES], filter[2];
    uint64_t *states,*published;
    bool *enabled;
    uint64_t tick,revision;
    unsigned fields;
};

static unsigned pack(uint64_t row,const Field *fields,unsigned n)
{
    unsigned result=0;
    for (unsigned i=0;i<n;i++) if (row&bit(fields[i].cell)) result|=1u<<i;
    return result;
}

static bool ground(Reference *r)
{
    const Model *m=r->m;
    const QIr *ir=m->ir;
    unsigned free_bits[BOOL_CELLS], count=0;
    uint64_t fixed=0;
    for (unsigned i=0;i<ir->ncells;i++) {
        if (ir->cells[i].mask==3) free_bits[count++]=i;
        else if (ir->cells[i].mask==2) fixed|=bit(i);
    }
    if (count>20) {
        fprintf(stderr,"verification requires at most 20 free Boolean cells, got %u\n",count);
        return false;
    }
    QWorld *w;
    WORLD(qi_instantiate(ir,1,NULL,&w,NULL));
    QNet *net=qw_net(w);
    QnCell cells[BOOL_CELLS];
    for (unsigned i=0;i<ir->ncells;i++) WORLD(qw_find(w,ir->cells[i].path,&cells[i]));
    for (unsigned code=0;code<(1u<<count);code++) {
        uint64_t row=fixed;
        for (unsigned i=0;i<count;i++) {
            unsigned v=(code>>i)&1;
            if (v) row|=bit(free_bits[i]);
            CHECK(qn_stage_set(net,cells[free_bits[i]],1u<<v)==QN_OK);
        }
        CHECK(qn_begin_epoch(net)==QN_OK);
        QnStatus status=qn_propagate(net);
        if (status==QN_CONTRADICTION) continue;
        CHECK(status==QN_OK);
        unsigned x=pack(row,m->before,m->bits), y=pack(row,m->after,m->bits);
        unsigned u=pack(row,m->command,m->controls);
        r->post[x][u]|=bit(y);
        r->value[x]|=bit(pack(row,m->observe,m->outputs));
        r->filter[pack(row,&m->sensor,m->readings)]|=bit(x);
    }
    qw_free(w);
    CHECK(!memcmp(r->post,m->post,sizeof r->post));
    CHECK(!memcmp(r->filter,m->filter,sizeof r->filter));
    for (unsigned i=0;i<(1u<<m->bits);i++) {
        bool legal=(m->filter[0]|m->filter[1])&bit(i);
        CHECK(r->value[i]==(legal ? bit(m->value[i]):0));
    }
    return true;
}

Reference *start_reference(const Model *m)
{
    Reference *r=calloc(1,sizeof *r);
    CHECK(r);
    r->m=m;
    r->fields=(1u<<m->outputs)-1;
    if (!ground(r)) { free(r); return NULL; }
    r->derived=new_relations(m);
    r->states=calloc(m->lanes,sizeof *r->states);
    r->published=calloc(m->lanes,sizeof *r->published);
    r->enabled=calloc(m->lanes,sizeof *r->enabled);
    CHECK(r->states && r->published && r->enabled);
    for (unsigned i=0;i<m->lanes;i++) r->states[i]=m->initial;
    return r;
}

uint64_t reference_state(const Reference *r,unsigned lane)
{
    CHECK(lane<r->m->lanes);
    return r->states[lane];
}

void stop_reference(Reference *r)
{
    if (!r) return;
    free(r->derived);
    free(r->states);
    free(r->published);
    free(r->enabled);
    free(r);
}

void compare_reference(Reference *r,const Request *in,const Engine *e,const Frame *frame)
{
    const Model *m=r->m;
    r->revision++;
    r->tick+=in->step;
    CHECK(frame->tick==r->tick && frame->revision==r->revision);
    CHECK(frame->previous_fields==r->fields);
    bool replace=in->fields && in->fields!=r->fields;
    if (in->fields) r->fields=in->fields;
    CHECK(frame->fields==r->fields);
    unsigned count=0, j=0, k=0, visible=0;
    const Row *view=current_view(e,&count);
    for (unsigned i=0;i<m->lanes;i++) {
        bool listed=j<in->count && in->patch[j].lane==i;
        if (in->step) {
            unsigned a=listed ? in->patch[j].symbol:in->base;
            unsigned u=a&((1u<<m->controls)-1);
            uint64_t after=0;
            for (unsigned x=0;x<(1u<<m->bits);x++)
                if (r->states[i]&bit(x)) after|=r->post[x][u];
            r->states[i]=after&r->filter[a>>m->controls];
            CHECK(r->states[i]);
        } else if (!in->fields) r->enabled[i]=in->all || listed;
        if (frame->representation) check_representation(e,i,r->states[i]);
        if (listed) j++;
        uint64_t answer=0;
        if (r->enabled[i]) {
            for (unsigned x=0;x<(1u<<m->bits);x++)
                if (r->states[i]&bit(x)) {
                    unsigned tuple=0;
                    for (unsigned j=0;j<m->outputs;j++)
                        if ((r->fields&(1u<<j)) && (m->value[x]&(1u<<j))) tuple|=1u<<j;
                    answer|=bit(tuple);
                }
            CHECK(visible<count && view[visible].lane==i && view[visible].tuples==answer);
            visible++;
        }
        uint64_t prior=r->published[i];
        if (prior!=answer || (replace && prior)) {
            CHECK(k<frame->count);
            Delta d=frame->changes[k++];
            CHECK(d.lane==i && d.remove==(replace ? prior:prior&~answer) && d.add==(replace ? answer:answer&~prior));
            r->published[i]=(prior&~d.remove)|d.add;
            CHECK(r->published[i]==answer);
        }
    }
    if (r->derived) check_relations(r->derived,e,frame,in->step);
    CHECK(k==frame->count && j==in->count && visible==count);
}
