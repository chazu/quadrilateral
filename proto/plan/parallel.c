#include "parallel.h"
#include "relate.h"
#include <pthread.h>

typedef struct {
    Team *team;
    unsigned index,offset;
    Model model;
    Engine *engine;
    Request in;
    pthread_t thread;
} Worker;

struct Team {
    unsigned count, created, lanes;
    pthread_mutex_t mutex;
    pthread_cond_t start,finish;
    uint64_t generation;
    unsigned running;
    bool stop;
    RelationState *derived;
    Frame results[MAX_WORKERS];
    Patch *patch;
    Delta *changes;
    unsigned input_room,output_room;
    Worker worker[];
};

static void *work(void *arg)
{
    Worker *w=arg;
    Team *t=w->team;
    uint64_t seen=0;
    CHECK(!pthread_mutex_lock(&t->mutex));
    for (;;) {
        while (!t->stop && seen==t->generation)
            CHECK(!pthread_cond_wait(&t->start,&t->mutex));
        if (t->stop) break;
        seen=t->generation;
        CHECK(!pthread_mutex_unlock(&t->mutex));
        accept_request(w->engine,&w->in,&t->results[w->index]);
        CHECK(!pthread_mutex_lock(&t->mutex));
        if (!--t->running) CHECK(!pthread_cond_signal(&t->finish));
    }
    CHECK(!pthread_mutex_unlock(&t->mutex));
    return NULL;
}

void team_free(Team *t)
{
    if (!t) return;
    CHECK(!pthread_mutex_lock(&t->mutex));
    t->stop=true;
    CHECK(!pthread_cond_broadcast(&t->start));
    CHECK(!pthread_mutex_unlock(&t->mutex));
    for (unsigned i=0;i<t->created;i++) CHECK(!pthread_join(t->worker[i].thread,NULL));
    for (unsigned i=0;i<t->count;i++) stop_engine(t->worker[i].engine);
    CHECK(!pthread_cond_destroy(&t->start));
    CHECK(!pthread_cond_destroy(&t->finish));
    CHECK(!pthread_mutex_destroy(&t->mutex));
    free(t->patch);
    free(t->changes);
    free(t->derived);
    free(t);
}

Team *team_new(const Model *m,const Proof *p,Policy policy,unsigned workers)
{
    if (workers<2 || workers>MAX_WORKERS || workers>m->lanes || m->subject) return NULL;
    Team *t=calloc(1,sizeof *t+workers*sizeof(Worker));
    CHECK(t);
    t->count=workers;
    t->lanes=m->lanes;
    t->derived=new_relations(m);
    CHECK(!pthread_mutex_init(&t->mutex,NULL));
    CHECK(!pthread_cond_init(&t->start,NULL));
    CHECK(!pthread_cond_init(&t->finish,NULL));
    for (unsigned i=0;i<workers;i++) {
        Worker *w=&t->worker[i];
        w->offset=i*m->lanes/workers;
        w->index=i;
        w->team=t;
        w->model=*m;
        w->model.lanes=(i+1)*m->lanes/workers-w->offset;
        w->model.rules=NULL;
        w->engine=start_engine(&w->model,p,policy);
        if (!w->engine || pthread_create(&w->thread,NULL,work,w)) {
            team_free(t);
            return NULL;
        }
        t->created++;
    }
    return t;
}

size_t team_payload(const Team *t)
{
    size_t total=0;
    for (unsigned i=0;i<t->count;i++) total+=retained(t->worker[i].engine);
    return total;
}

size_t team_allocated(const Team *t)
{
    size_t total=sizeof *t+t->count*sizeof(Worker)+(t->derived ? relation_size():0)+
        t->input_room*sizeof(Patch)+t->output_room*sizeof(Delta);
    for (unsigned i=0;i<t->count;i++) total+=allocated(t->worker[i].engine);
    return total;
}

/* Validate all shards before waking any worker. A bad final reading
 * must leave the other shards at the same revision for a retry. */
static bool split(Team *t,const Request *in,char *why,size_t length)
{
    if (in->count>t->lanes || (in->count && !in->patch)) {
        snprintf(why,length,"invalid partition input");
        return false;
    }
    if (t->input_room<in->count) {
        t->input_room=in->count;
        t->patch=realloc(t->patch,in->count*sizeof(Patch));
        CHECK(t->patch);
    }
    unsigned j=0;
    for (unsigned i=0;i<t->count;i++) {
        Worker *w=&t->worker[i];
        unsigned a=j;
        while (j<in->count && in->patch[j].lane<w->offset+w->model.lanes) {
            Patch patch=in->patch[j];
            if (patch.lane<w->offset) {
                snprintf(why,length,"invalid lane ordering across partitions");
                return false;
            }
            patch.lane-=w->offset;
            t->patch[j++]=patch;
        }
        w->in=*in;
        w->in.patch=j>a ? &t->patch[a]:NULL;
        w->in.count=j-a;
        char detail[128];
        if (!prepare(w->engine,&w->in,&t->results[i],detail,sizeof detail)) {
            snprintf(why,length,"partition %u (offset %u): %s",i,w->offset,detail);
            return false;
        }
    }
    if (j!=in->count) { snprintf(why,length,"lane outside population"); return false; }
    return true;
}

bool team_execute(Team *t,const Request *in,Frame *out,char *why,size_t length)
{
    if (!split(t,in,why,length)) return false;
    CHECK(!pthread_mutex_lock(&t->mutex));
    t->running=t->count;
    t->generation++;
    CHECK(!pthread_cond_broadcast(&t->start));
    while (t->running) CHECK(!pthread_cond_wait(&t->finish,&t->mutex));
    CHECK(!pthread_mutex_unlock(&t->mutex));

    const Frame *head=&t->results[0];
    Frame f={.tick=head->tick,.revision=head->revision,.fields=head->fields,.previous_fields=head->previous_fields,
             .reason="partitions",.policy=head->policy};
    unsigned changes=0;
    for (unsigned i=0;i<t->count;i++) changes+=t->results[i].count;
    if (changes>t->output_room) {
        t->output_room=changes;
        t->changes=realloc(t->changes,changes*sizeof(Delta));
        CHECK(t->changes);
    }
    bool switching=false;
    const Engine *parts[MAX_WORKERS];
    for (unsigned i=0;i<t->count;i++) {
        const Worker *w=&t->worker[i];
        const Frame *b=&t->results[i];
        parts[i]=w->engine;
        CHECK(f.tick==b->tick && f.revision==b->revision && f.fields==b->fields && f.previous_fields==b->previous_fields);
        if (f.policy!=b->policy) f.policy=AUTO;
        f.demand+=b->demand;
        f.validations+=b->validations;
        f.guard_work+=b->guard_work;
        f.transitions+=b->transitions;
        f.restored+=b->restored;
        f.promoted+=b->promoted;
        f.map_work+=b->map_work;
        f.packed+=b->packed;
        if (b->history>f.history) f.history=b->history;
        if (b->switch_bytes) switching=true;
        f.switch_bytes+=b->switch_bytes ? b->switch_bytes:retained(w->engine);
        if (b->policy==COMPOSED) {
            for (unsigned j=CONTINUOUS;j<=DEFERRED;j++) f.parts[j]+=b->parts[j];
        } else if (in->step) f.parts[b->policy]++;
        for (unsigned j=0;j<b->count;j++) {
            Delta d=b->changes[j];
            d.lane+=w->offset;
            t->changes[f.count++]=d;
        }
    }
    if (!switching) f.switch_bytes=0;
    f.changes=t->changes;
    if (t->derived) publish_partitions(t->derived,parts,t->results,t->count,&f,in->step);
    *out=f;
    return true;
}

/* Compare the complete streams, including order. A digest alone
 * cannot establish equivalence or detect two compensating errors. */
static void check_all_lanes(const Engine *e,const Reference *r,unsigned offset)
{
    for (unsigned j=0;j<engine_lanes(e);j++) check_representation(e,j,reference_state(r,offset+j));
}

static void compare_frames(const Frame *f,const Frame *ref)
{
    CHECK(f->tick==ref->tick && f->revision==ref->revision && f->count==ref->count);
    CHECK(f->fields==ref->fields && f->previous_fields==ref->previous_fields && f->demand==ref->demand);
    for (unsigned i=0;i<f->count;i++) {
        Delta a=f->changes[i],b=ref->changes[i];
        CHECK(a.lane==b.lane && a.remove==b.remove && a.add==b.add);
    }
    CHECK(f->nrelations==ref->nrelations);
    for (unsigned i=0;i<f->nrelations;i++) {
        RuleChange a=f->relations[i],b=ref->relations[i];
        CHECK(a.name==b.name && a.arc==b.arc && a.change==b.change);
    }
}

void compare_serial(const Engine *e,const Frame *f,const Engine *serial,const Frame *ref,const Reference *oracle)
{
    compare_frames(f,ref);
    unsigned n,k;
    const Row *rows=current_view(serial,&n),*other=current_view(e,&k);
    CHECK(n==k);
    for (unsigned j=0;j<k;j++) CHECK(rows[j].lane==other[j].lane && rows[j].tuples==other[j].tuples);
    if (f->representation) check_all_lanes(e,oracle,0);
}

void compare_team(const Team *t,const Frame *f,const Engine *serial,const Frame *ref,const Reference *oracle)
{
    compare_frames(f,ref);
    unsigned n,pos=0;
    const Row *rows=current_view(serial,&n);
    for (unsigned i=0;i<t->count;i++) {
        const Worker *w=&t->worker[i];
        unsigned k;
        const Row *part=current_view(w->engine,&k);
        if (t->results[i].representation) check_all_lanes(w->engine,oracle,w->offset);
        for (unsigned j=0;j<k;j++,pos++) {
            CHECK(pos<n && part[j].lane+w->offset==rows[pos].lane);
            CHECK(part[j].tuples==rows[pos].tuples);
        }
    }
    CHECK(pos==n);
}
