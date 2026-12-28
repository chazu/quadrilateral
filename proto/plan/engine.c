#include "compose.h"
#include "relate.h"
#include "fidelity.h"

const char *const policy_name[POLICIES]={"auto","continuous","incremental","deferred","composed"};

/* For a fixed program the exception count determines the representation.
 * A frame owns exactly one allocation of either patches or packed codes. */
typedef struct { unsigned base,count; void *data; } Entry;
struct Engine {
    const Proof *proof;
    const Model *model;
    const Representation *rep;
    unsigned input_width;
    Network *net;
    RelationState *derived;
    unsigned n;
    Policy mode;
    uint8_t *state;
    uint64_t *again;
    unsigned words, active, previous;
    uint64_t credit;
    Entry *log;
    unsigned length, used, head;
    bool headers_fit;
    size_t patches, log_bytes, packed_bytes;
    unsigned packed;
    Row *view;
    unsigned demand, fields;
    Delta *delta;
    unsigned room;
    Frame frame;
};

static void allocate_live(Engine *e)
{
    e->state=malloc(e->n);
    CHECK(e->state);
    if (e->mode!=CONTINUOUS) {
        e->again=calloc(e->words,sizeof *e->again);
        CHECK(e->again);
    }
    e->previous=LETTERS;
}

static void discard(Engine *e)
{
    free(e->state);
    free(e->again);
    e->state=NULL;
    e->again=NULL;
    e->active=0;
}

/* A pad byte permits the last packed value to cross a byte boundary. */
static size_t live_bytes(const Representation *r,unsigned n)
{
    return (n*r->width+7)/8+1;
}

static unsigned unpack(const uint8_t *v,unsigned lane,unsigned width)
{
    if (!width) return 0;
    unsigned i=lane*width;
    return ((v[i/8]|(v[i/8+1]<<8))>>(i%8))&((1u<<width)-1);
}

static void put(uint8_t *v,unsigned lane,unsigned width,unsigned x)
{
    if (!width) return;
    unsigned i=lane*width,k=i/8,shift=i%8;
    unsigned mask=((1u<<width)-1)<<shift;
    unsigned pair=((v[k]|(v[k+1]<<8))&~mask)|(x<<shift);
    v[k]=pair;
    v[k+1]=pair>>8;
}

static void start_representation(Engine *e,const Model *m)
{
    const Fidelity *f=m->fidelity;
    e->model=m;
    e->rep=select_representation(f,0);
    e->state=calloc(live_bytes(e->rep,e->n),1);
    CHECK(e->state);
    unsigned initial=e->rep->encode[__builtin_ctzll(m->initial)];
    for (unsigned i=0;i<e->n;i++) put(e->state,i,e->rep->width,initial);
    e->input_width=m->controls<=1 ? 1:m->controls==2 ? 2:4;
    e->packed_bytes=(m->lanes*e->input_width+7)/8;
    e->length=f->history;
    if (e->length) {
        e->log=calloc(e->length,sizeof *e->log);
        CHECK(e->log);
    }
    e->mode=e->frame.policy=CONTINUOUS;
}

Engine *start_engine(const Model *m,const Proof *p,Policy mode)
{
    if (mode>=POLICIES || (mode==DEFERRED && p->blocked)) return NULL;
    Engine *e=calloc(1,sizeof *e);
    CHECK(e);
    e->n=m->lanes;
    e->words=(e->n+63)/64;
    e->proof=p;
    e->derived=new_relations(m);
    e->input_width=p->code_bits;
    e->packed_bytes=(m->lanes*p->code_bits+7)/8;
    e->fields=p->fields;
    if (mode==AUTO && m->fidelity && !m->fidelity->fallback) {
        start_representation(e,m);
        return e;
    }
    if (mode==COMPOSED) {
        e->net=network_new(m,p);
        if (!e->net) mode=AUTO;
    }
    e->mode=mode;
    if (e->net) { e->frame.policy=COMPOSED; return e; }
    e->headers_fit=mode!=AUTO || p->blocked ||
        p->recovery*sizeof(Entry)<=e->n+e->words*sizeof *e->again;
    if (e->headers_fit && (mode==AUTO || mode==DEFERRED) && !p->blocked && p->recovery) {
        e->length=p->recovery;
        e->log=calloc(e->length,sizeof *e->log);
        CHECK(e->log);
    }
    if (mode!=DEFERRED && (mode!=AUTO || p->blocked || !e->headers_fit)) {
        allocate_live(e);
        memset(e->state,1,e->n);
    }
    e->frame.policy=mode==AUTO ? (e->state ? CONTINUOUS:DEFERRED):mode;
    return e;
}

void stop_engine(Engine *e)
{
    if (!e) return;
    if (e->net) network_free(e->net);
    discard(e);
    for (unsigned i=0;i<e->length;i++) free(e->log[i].data);
    free(e->log);
    free(e->derived);
    free(e->view);
    free(e->delta);
    free(e);
}

unsigned engine_lanes(const Engine *e) { return e->n; }

/* State payload excludes the immutable program, incoming request,
 * demanded view and delivery buffer shared by all methods. */
size_t retained(const Engine *e)
{
    if (e->net) return network_bytes(e->net);
    size_t live=e->rep ? live_bytes(e->rep,e->n):e->state ? e->n:0;
    return live+(e->again ? e->words*sizeof *e->again:0)
        +e->length*sizeof *e->log+e->log_bytes;
}

size_t allocated(const Engine *e)
{
    return sizeof *e+(e->derived ? relation_size():0)+(e->net ? network_overhead():0)+retained(e)+e->demand*sizeof(Row)+e->room*sizeof(Delta);
}

const Row *current_view(const Engine *e,unsigned *count)
{
    *count=e->demand;
    return e->view;
}

static bool packed(const Engine *e,unsigned count)
{
    return count*sizeof(Patch)>=e->packed_bytes;
}

static size_t payload(const Engine *e,unsigned count)
{
    return packed(e,count) ? e->packed_bytes:count*sizeof(Patch);
}

static void pack(const Engine *e,uint8_t *bytes,const Request *in)
{
    const Proof *p=e->proof;
    unsigned mask=(1u<<e->input_width)-1;
    memset(bytes,(e->rep ? in->base:p->encode[in->base])*(255/mask),e->packed_bytes);
    for (unsigned i=0;i<in->count;i++) {
        unsigned pos=in->patch[i].lane*e->input_width, shift=pos%8;
        unsigned value=e->rep ? in->patch[i].symbol:p->encode[in->patch[i].symbol];
        bytes[pos/8]=(bytes[pos/8]&~(mask<<shift))|(value<<shift);
    }
}

static void remember(Engine *e,const Request *in)
{
    if (!e->length) return;
    Entry *slot=&e->log[e->head];
    e->patches-=slot->count;
    e->log_bytes-=payload(e,slot->count);
    e->packed-=packed(e,slot->count);
    free(slot->data);
    *slot=(Entry){.base=in->base,.count=in->count};
    if (in->count) {
        size_t bytes=payload(e,in->count);
        slot->data=malloc(bytes);
        CHECK(slot->data);
        if (packed(e,in->count)) {
            pack(e,slot->data,in);
            e->packed++;
        } else memcpy(slot->data,in->patch,bytes);
        e->log_bytes+=bytes;
    }
    e->patches+=in->count;
    if (e->used<e->length) e->used++;
    e->head=(e->head+1)%e->length;
}

static unsigned lookup(const Engine *e,const Entry *slot,unsigned lane)
{
    if (!slot->count) return slot->base;
    if (packed(e,slot->count)) {
        unsigned bits=e->input_width, pos=bits*lane;
        const uint8_t *bytes=slot->data;
        unsigned code=(bytes[pos/8]>>(pos%8))&((1u<<bits)-1);
        return e->rep ? code:e->proof->decode[code];
    }
    const Patch *patch=slot->data;
    unsigned low=0,high=slot->count;
    while (low<high) {
        unsigned mid=low+(high-low)/2;
        if (patch[mid].lane<lane) low=mid+1;
        else high=mid;
    }
    if (low<slot->count && patch[low].lane==lane) return patch[low].symbol;
    return slot->base;
}

/* The start set and depth stay fixed for one switch. Adjacent lanes
 * with identical inputs have the same image even if their codes differ. */
typedef struct { uint64_t image; uint8_t inputs[MAX_HISTORY]; } Image;

static unsigned detailed(const Engine *e,unsigned lane,uint64_t *work,Image *last)
{
    unsigned n=e->rep->depth<e->used ? e->rep->depth:e->used;
    CHECK(n==e->rep->depth || n==e->frame.tick);
    uint8_t inputs[MAX_HISTORY];
    unsigned j=e->head>=n ? e->head-n:e->head+e->length-n;
    for (unsigned i=0;i<n;i++) {
        inputs[i]=lookup(e,&e->log[j],lane);
        if (++j==e->length) j=0;
    }
    unsigned code=unpack(e->state,lane,e->rep->width);
    uint64_t states;
    if (last && last->image && !memcmp(last->inputs,inputs,n)) states=last->image;
    else {
        states=suffix_image(e->model,e->rep,inputs,n,work);
        if (last) {
            last->image=states;
            memcpy(last->inputs,inputs,n);
        }
    }
    states&=e->rep->fiber[code];
    CHECK(states && !(states&(states-1)));
    return take_bit(&states);
}

void check_representation(const Engine *e,unsigned lane,uint64_t actual)
{
    uint64_t work=0;
    CHECK(e->rep && bit(detailed(e,lane,&work,NULL))==actual);
}

/* A change of representation takes no simulation time. When the
 * target factors through the old projection, every preimage agrees. */
static void choose(Engine *e,const Request *in)
{
    unsigned count=(in->step || in->fields) ? e->demand:in->all ? e->n:in->count;
    unsigned fields=in->fields ? in->fields:e->fields;
    const Representation *old=e->rep, *next=select_representation(e->model->fidelity,count ? fields:0);
    e->frame.previous_model=old->name;
    e->frame.representation=next->name;
    if (old==next) return;
    size_t bytes=live_bytes(next,e->n);
    e->frame.switch_bytes=retained(e)+bytes;
    uint8_t *state=calloc(bytes,1);
    CHECK(state);
    Image last={0};
    for (unsigned i=0;i<e->n;i++) {
        unsigned x;
        if (next->keep&~old->keep) {
            x=detailed(e,i,&e->frame.map_work,&last);
            e->frame.restored++;
            e->frame.promoted++;
        } else {
            unsigned a=unpack(e->state,i,old->width);
            x=__builtin_ctzll(old->fiber[a]);
        }
        put(state,i,next->width,next->encode[x]);
        e->frame.map_work++;
    }
    free(e->state);
    e->state=state;
    e->rep=next;
}

static void evolve(Engine *e,const Request *in)
{
    remember(e,in);
    const Representation *r=e->rep;
    unsigned j=0;
    for (unsigned i=0;i<e->n;i++) {
        unsigned u=j<in->count && in->patch[j].lane==i ? in->patch[j++].symbol:in->base;
        unsigned a=unpack(e->state,i,r->width);
        put(e->state,i,r->width,r->next[a][u]);
    }
    e->frame.transitions+=e->n;
    e->frame.tick++;
    e->frame.reason="representation";
}

/* A short log still begins at the real prior. Otherwise at least one
 * reachable class accepts the retained suffix. All successful starts
 * end in the same class. A failed candidate is not a failed history. */
static uint8_t recover(const Engine *e,unsigned lane,unsigned depth,uint64_t *work)
{
    const Proof *p=e->proof;
    CHECK(!p->blocked && e->length==p->recovery);
    CHECK(e->used==e->length || e->used==e->frame.tick);
    CHECK(depth<=e->length);
    unsigned n=depth<e->used ? depth:e->used;
    unsigned candidates=p->conditional && e->frame.tick>n ? p->count:1;
    for (unsigned start=1;start<=candidates;start++) {
        if (p->rep[start]!=start) continue;
        uint8_t state=start;
        unsigned i=e->head>=n ? e->head-n:e->head+e->length-n;
        for (unsigned j=0;j<n && state;j++) {
            unsigned a=lookup(e,&e->log[i],lane);
            state=p->next[state][a];
            (*work)++;
            if (++i==e->length) i=0;
        }
        if (state) return state;
    }
    CHECK(0);
    return 0;
}

static uint8_t replay(Engine *e,unsigned lane,unsigned depth)
{
    e->frame.restored++;
    return recover(e,lane,depth,&e->frame.transitions);
}

static void recover_all(Engine *e)
{
    CHECK(!e->state && (e->used==e->length || e->used==e->frame.tick));
    allocate_live(e);
    e->frame.promoted+=e->n;
    for (unsigned i=0;i<e->n;i++) e->state[i]=replay(e,i,e->length);
    e->frame.policy=CONTINUOUS;
}

/* Automatic evaluation reserves at most one live vector's payload
 * for a sparse log. Never evict a necessary frame while cold. */
static bool fits_log(const Engine *e,const Request *in)
{
    if (!e->headers_fit) return false;
    if (!e->length || e->mode!=AUTO) return true;
    size_t bytes=e->log_bytes-payload(e,e->log[e->head].count)+payload(e,in->count);
    size_t live=e->n+e->words*sizeof *e->again;
    return e->length*sizeof *e->log+bytes<=live;
}

static void forget_log(Engine *e)
{
    for (unsigned i=0;i<e->length;i++) {
        free(e->log[i].data);
        e->log[i]=(Entry){0};
    }
    e->head=e->used=0;
    e->patches=e->log_bytes=e->packed=0;
}

static uint64_t result(Engine *e,unsigned lane)
{
    const Proof *p=e->proof;
    if (e->rep) {
        CHECK(!(e->fields&~e->rep->fields));
        return bit(e->rep->value[unpack(e->state,lane,e->rep->width)]&e->fields);
    }
    if (e->net) return network_read(e->net,lane,&e->frame);
    unsigned i=e->state ? e->state[lane]:replay(e,lane,p->window[e->fields]);
    return e->fields==p->fields ? p->result[i]:project_tuples(p->result[i],e->fields);
}

static void emit(Engine *e,unsigned lane,uint64_t old,uint64_t fresh)
{
    bool replace=e->frame.previous_fields!=e->fields;
    if (!replace && old==fresh) return;
    unsigned i=e->frame.count++;
    if (i==e->room) {
        e->room=e->room ? 2*e->room:16;
        e->delta=realloc(e->delta,e->room*sizeof *e->delta);
        CHECK(e->delta);
    }
    e->delta[i]=(Delta){lane,replace ? old:old&~fresh,replace ? fresh:fresh&~old};
}

static void refresh(Engine *e,Row *row)
{
    uint64_t fresh=result(e,row->lane);
    emit(e,row->lane,row->tuples,fresh);
    row->tuples=fresh;
}

static Row *find_row(Engine *e,unsigned lane)
{
    if (e->demand==e->n) return &e->view[lane];
    unsigned low=0, high=e->demand;
    while (low<high) {
        unsigned mid=low+(high-low)/2;
        if (e->view[mid].lane<lane) low=mid+1;
        else high=mid;
    }
    return low<e->demand && e->view[low].lane==lane ? &e->view[low]:NULL;
}

/* Price sparse work using the candidate frontier and the exception
 * counts in the next replay window. These estimates are not timings. */
static Policy select_step(Engine *e,const Request *in,bool store,bool broad,const char **reason)
{
    const Proof *p=e->proof;
    if (e->mode!=AUTO) { *reason="forced"; return e->mode; }
    if (!p->recovery) { *reason="constant"; return DEFERRED; }
    bool local=e->state && e->previous==p->symbol[in->base];
    uint64_t dirty=local ? e->active+in->count:e->n;
    uint64_t incremental=e->words+4*dirty;
    Policy live=incremental<e->n ? INCREMENTAL:CONTINUOUS;
    *reason=live==INCREMENTAL ? "small-frontier":"bulk";
    if (!store || p->blocked) {
        e->credit=0;
        if (!store && !broad) *reason="log-budget";
        return live;
    }
    unsigned depth=p->window[e->fields];
    uint64_t lookups=depth;
    for (unsigned j=1;j<depth && j<=e->used;j++) {
        unsigned i=e->head>=j ? e->head-j:e->head+e->length-j;
        if (packed(e,e->log[i].count)) lookups++;
        else for (unsigned k=e->log[i].count;k;k>>=1) lookups++;
    }
    bool dense=packed(e,in->count);
    if (depth && dense) lookups++;
    else if (depth) for (unsigned k=in->count;k;k>>=1) lookups++;
    uint64_t sparse=depth ? (lookups+1)*e->demand:0;
    if (dense) sparse+=e->packed_bytes+in->count;
    if (p->conditional) {
        uint64_t groups=e->packed || dense ? e->n:1+e->patches+in->count;
        sparse+=groups*(1+e->length)*p->classes;
    }
    uint64_t work=live==INCREMENTAL ? incremental:e->n;
    if (sparse>=work) {
        e->credit=0;
        if (!e->state) *reason="recover-all";
        return live;
    }
    /* One cheap step cannot justify repeated reconstruction. Accumulate
     * potential savings while demand stays sparse. Never use this
     * estimate to bypass the separate completeness test. */
    if (e->state) {
        e->credit+=work-sparse;
        if (e->used+1<e->length && e->used!=e->frame.tick) {
            *reason="refill";
            return live;
        }
        if (e->credit<(uint64_t)e->length*e->n) {
            *reason="rebuild-cost";
            return live;
        }
    }
    e->credit=0;
    *reason="sparse-demand";
    return DEFERRED;
}

/* The membership request changes no simulated state. Keep previous
 * values for retained lanes, even when no detailed state is live. */
static void watch(Engine *e,const Request *in)
{
    unsigned count=in->all ? e->n:in->count;
    if (2*count>=e->n) e->credit=0;
    if (e->mode==AUTO && !e->state && e->proof->window[e->fields] && 2*count>=e->n) {
        recover_all(e);
        e->frame.reason="widen";
    }
    Row *next=count ? malloc(count*sizeof *next):NULL;
    CHECK(!count || next);
    unsigned j=0;
    for (unsigned i=0;i<count;i++) {
        unsigned lane=in->all ? i:in->patch[i].lane;
        while (j<e->demand && e->view[j].lane<lane) {
            emit(e,e->view[j].lane,e->view[j].tuples,0);
            j++;
        }
        if (j<e->demand && e->view[j].lane==lane) next[i]=e->view[j++];
        else {
            next[i]=(Row){lane,result(e,lane)};
            emit(e,lane,0,next[i].tuples);
        }
    }
    for (;j<e->demand;j++) emit(e,e->view[j].lane,e->view[j].tuples,0);
    free(e->view);
    e->view=next;
    e->demand=count;
}

/* A clean lane had no exception, kept its class and will receive the
 * same effective input. Its successor and its answer cannot change. */
static void advance(Engine *e,const Request *in,bool sparse)
{
    const Proof *p=e->proof;
    uint64_t *frontier=e->again;
    sparse=sparse && e->previous==p->symbol[in->base];
    CHECK(!sparse || frontier);
    if (sparse) for (unsigned i=0;i<in->count;i++) {
        unsigned lane=in->patch[i].lane;
        frontier[lane/64]|=bit(lane%64);
    }
    unsigned j=0;
    e->active=0;
    for (unsigned w=0;w<e->words;w++) {
        unsigned left=e->n-64*w;
        uint64_t pending=sparse ? frontier[w]:left>=64 ? UINT64_MAX:bit(left)-1;
        uint64_t again=0;
        while (pending) {
            unsigned lane=64*w+take_bit(&pending);
            unsigned a=in->base;
            if (j<in->count && in->patch[j].lane==lane) a=in->patch[j++].symbol;
            uint8_t old=e->state[lane], next=p->next[old][a];
            CHECK(next);
            e->state[lane]=next;
            e->frame.transitions++;
            if (frontier && (next!=old || p->symbol[a]!=p->symbol[in->base])) {
                again|=bit(lane%64);
                e->active++;
            }
            if (sparse && p->result[next]!=p->result[old]) {
                Row *row=find_row(e,lane);
                if (row) refresh(e,row);
            }
        }
        if (frontier) frontier[w]=again;
    }
    CHECK(j==in->count);
    e->previous=p->symbol[in->base];
    if (!sparse) for (unsigned i=0;i<e->demand;i++) refresh(e,&e->view[i]);
}

static void fields(Engine *e,unsigned selected)
{
    e->frame.reason="fields";
    if (selected==e->fields) return;
    e->fields=selected;
    e->frame.fields=selected;
    e->credit=0;
    if (e->mode==AUTO && !e->state && e->proof->window[selected] && 2*e->demand>=e->n) {
        recover_all(e);
        e->frame.reason="widen";
    }
    for (unsigned i=0;i<e->demand;i++) refresh(e,&e->view[i]);
}

static void step(Engine *e,const Request *in)
{
    unsigned depth=e->proof->window[e->fields];
    bool broad=e->mode==AUTO && e->state && e->length && depth && (depth+1)*e->demand>=e->n;
    bool store=!broad && fits_log(e,in);
    if (!store) {
        if (!e->state) recover_all(e);
        if (e->used) forget_log(e);
    }
    Policy mode=select_step(e,in,store,broad,&e->frame.reason);
    e->frame.policy=mode;
    e->frame.tick++;
    if (store) remember(e,in);
    if (mode==DEFERRED) discard(e);
    else if (e->state) {
        advance(e,in,mode==INCREMENTAL);
        return;
    } else {
        /* The log includes this step. Do not advance those values twice. */
        recover_all(e);
    }
    if (!depth) return;
    for (unsigned i=0;i<e->demand;i++) refresh(e,&e->view[i]);
}

/* In the absence of a live vector, two lanes untouched by every
 * retained exception and the new input have one common history.
 * Validate one representative of that group and every exception. */
static bool validate_readings(const Engine *e,const Request *in,Frame *f,char *why,size_t length)
{
    unsigned cursor[MAX_HISTORY]={0}, j=0;
    bool default_checked=false;
    for (unsigned i=0;i<e->n;) {
        if (!e->state && !e->packed) {
            unsigned first=j<in->count ? in->patch[j].lane:e->n;
            for (unsigned k=0;k<e->used;k++) {
                const Entry *old=&e->log[k];
                const Patch *patch=old->data;
                while (cursor[k]<old->count && patch[cursor[k]].lane<i) cursor[k]++;
                if (cursor[k]<old->count && patch[cursor[k]].lane<first)
                    first=patch[cursor[k]].lane;
            }
            if (i<first && default_checked) {
                i=first;
                continue;
            }
            if (i<first) default_checked=true;
        }
        unsigned a=in->base;
        if (j<in->count && in->patch[j].lane==i) a=in->patch[j++].symbol;
        unsigned old=e->state ? e->state[i]:recover(e,i,e->length,&f->guard_work);
        f->validations++;
        if (!e->proof->next[old][a]) {
            snprintf(why,length,"reading contradicts history for lane %u",i);
            return false;
        }
        i++;
    }
    return true;
}

static bool validate(const Engine *e,const Request *in,Frame *f,char *why,size_t length)
{
    const Proof *p=e->proof;
    if (in->fields && (in->step || in->all || in->count || in->fields>p->fields)) {
        snprintf(why,length,"invalid field selection");
        return false;
    }
    if (in->base>=p->letters || (in->all && (in->step || in->count)) ||
        in->count>e->n || (in->count && !in->patch)) {
        snprintf(why,length,"invalid default or selection");
        return false;
    }
    for (unsigned i=0;i<in->count;i++) {
        Patch patch=in->patch[i];
        if (patch.lane>=e->n || (i && patch.lane<=in->patch[i-1].lane) ||
            (in->step && patch.symbol>=p->letters)) {
            snprintf(why,length,"invalid lane, input or ordering at index %u",i);
            return false;
        }
    }
    if (!in->step) return true;
    if (!p->conditional) {
        if (in->count<e->n && !p->next[1][in->base]) {
            snprintf(why,length,"impossible default reading");
            return false;
        }
        for (unsigned j=0;j<in->count;j++) if (!p->next[1][in->patch[j].symbol]) {
            snprintf(why,length,"impossible reading for lane %u",in->patch[j].lane);
            return false;
        }
    } else return validate_readings(e,in,f,why,length);
    return true;
}

bool prepare(const Engine *e,const Request *in,Frame *f,char *why,size_t length)
{
    *f=(Frame){.revision=e->frame.revision+1,.tick=e->frame.tick,
             .previous_fields=e->fields,.fields=e->fields,
             .policy=e->frame.policy,.reason="demand"};
    return validate(e,in,f,why,length);
}

void accept_request(Engine *e,const Request *in,Frame *out)
{
    e->frame=*out;
    if (e->rep) choose(e,in);
    if (in->step && e->rep) {
        evolve(e,in);
        for (unsigned i=0;i<e->demand;i++) refresh(e,&e->view[i]);
    } else if (in->step && e->net) {
        e->frame.reason="components";
        network_step(e->net,in,e->demand,&e->frame);
        for (unsigned i=0;i<e->demand;i++) refresh(e,&e->view[i]);
    } else if (in->step) {
        /* Coalesce equivalent inputs before pricing or retaining them. */
        const uint8_t *symbol=e->proof->symbol;
        Request effective=*in;
        Patch *small=NULL;
        for (unsigned j=0;j<in->count;j++) {
            Patch v=in->patch[j];
            if (symbol[v.symbol]==symbol[in->base]) {
                if (!small) {
                    small=malloc(in->count*sizeof *small);
                    CHECK(small);
                    memcpy(small,in->patch,j*sizeof *small);
                    effective.patch=small;
                    effective.count=j;
                }
            } else if (small) small[effective.count++]=v;
        }
        step(e,&effective);
        free(small);
    } else if (in->fields) fields(e,in->fields);
    else watch(e,in);
    e->frame.changes=e->delta;
    e->frame.demand=e->demand;
    e->frame.history=e->net ? network_history(e->net):e->used;
    e->frame.packed=e->packed;
    if (e->derived) publish_relations(e->derived,e,&e->frame,in->step);
    *out=e->frame;
}

bool execute(Engine *e,const Request *in,Frame *out,char *why,size_t length)
{
    Frame f;
    if (!prepare(e,in,&f,why,length)) return false;
    accept_request(e,in,&f);
    *out=f;
    return true;
}
