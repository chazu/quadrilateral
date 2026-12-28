#include "compose.h"

/* A component owns a disjoint set of old coordinates. It sends the
 * smallest context-independent class required by each direct consumer.
 * A representative uses the original bit positions. */
typedef struct {
    unsigned mask, inputs, upstream, depth;
    uint8_t message[REGISTERS][STATES];
    unsigned classes[REGISTERS];
    uint8_t *value;
    uint64_t *dirty;
    unsigned pending, previous;
} Part;

typedef struct { unsigned base,count; Patch *patch; } Command;

struct Network {
    const Model *model;
    unsigned count, initial, uses[OUTPUTS], relevant, words;
    uint8_t next[STATES][COMMANDS];
    Part part[REGISTERS];
    Command *log;
    unsigned depth, head, used;
    size_t patches;
};

static unsigned changed_inputs(const Network *net,unsigned result,bool commands)
{
    const Model *m=net->model;
    unsigned used=0, n=1u<<m->bits;
    for (unsigned i=0;i<(commands ? m->controls:m->bits);i++)
        for (unsigned x=0;x<n;x++) for (unsigned u=0;u<(1u<<m->controls);u++) {
            unsigned a=commands ? x:x^(1u<<i), b=commands ? u^(1u<<i):u;
            if ((net->next[x][u]^net->next[a][b])&result) used|=1u<<i;
        }
    return used;
}

/* Split the live part of the graph into strongly connected components
 * after closing each owner's coordinates under simultaneous updates.
 * A source has no dependencies left among unassigned groups. */
static void components(Network *net)
{
    const Model *m=net->model;
    unsigned deps[REGISTERS]={0}, live=0;
    for (unsigned i=0;i<m->bits;i++) {
        deps[i]=changed_inputs(net,1u<<i,false);
        for (unsigned x=0;x<(1u<<m->bits);x++) {
            unsigned d=m->value[x]^m->value[x^(1u<<i)];
            if (d) live|=1u<<i;
            for (unsigned k=0;k<m->outputs;k++) if (d&(1u<<k)) net->uses[k]|=1u<<i;
        }
    }
    unsigned prior;
    do {
        prior=live;
        for (unsigned i=0;i<m->bits;i++) if (live&(1u<<i)) live|=deps[i];
    } while (live!=prior);
    net->relevant=live;
    for (unsigned i=0;i<m->bits;i++) for (unsigned j=0;j<m->bits;j++)
        if ((live&(1u<<j)) && m->ir->cells[m->before[i].cell].phen==m->ir->cells[m->before[j].cell].phen)
            deps[i]|=1u<<j;
    for (unsigned k=0;k<m->bits;k++) for (unsigned i=0;i<m->bits;i++)
        if (deps[i]&(1u<<k)) deps[i]|=deps[k];
    while (live) {
        unsigned before=live;
        for (unsigned i=0;i<m->bits;i++) if (live&(1u<<i)) {
            unsigned mask=deps[i]&live;
            bool source=true;
            for (unsigned j=0;j<m->bits;j++) if ((mask&(1u<<j)) && !(deps[j]&(1u<<i))) source=false;
            if (!source) continue;
            Part *g=&net->part[net->count++];
            g->mask=mask;
            g->inputs=changed_inputs(net,mask,true);
            live&=~mask;
        }
        CHECK(live!=before);
    }
}

static bool interchangeable(const Network *net,unsigned mask,unsigned dest,unsigned a,unsigned b)
{
    const Model *m=net->model;
    for (unsigned x=0;x<(1u<<m->bits);x++) if (!(x&mask))
        for (unsigned u=0;u<(1u<<m->controls);u++)
            if ((net->next[x|a][u]^net->next[x|b][u])&dest) return false;
    return true;
}

static void messages(Network *net)
{
    for (unsigned j=0;j<net->count;j++) {
        Part *to=&net->part[j];
        for (unsigned i=0;i<net->count;i++) {
            Part *from=&net->part[i];
            for (unsigned x=0;x<=from->mask;x++) if (!(x&~from->mask)) {
                unsigned y=0;
                while (y<x && ((y&~from->mask) ||
                    !interchangeable(net,from->mask,to->mask,x,y))) y++;
                from->message[j][x]=y;
                from->classes[j]+=x==y;
            }
            if (from->classes[j]>1) {
                CHECK(i<=j);
                to->upstream|=1u<<i;
            }
        }
    }
}

/* Forgetting for each part under common external commands, including
 * the history of all upstream ports. No independent port guesses. */
static void horizons(Network *net)
{
    const Model *m=net->model;
    unsigned n=1u<<m->bits;
    uint64_t pair[STATES]={0};
    for (unsigned i=0;i<n;i++) pair[i]=n==64 ? UINT64_MAX:bit(n)-1;
    for (unsigned j=0;j<net->count;j++) net->part[j].depth=UNBOUNDED;
    for (unsigned h=0;;h++) {
        unsigned differ=0;
        uint64_t next[STATES]={0};
        for (unsigned i=0;i<n;i++) {
            uint64_t partners=pair[i];
            while (partners) {
                unsigned j=take_bit(&partners);
                differ|=i^j;
                for (unsigned u=0;u<(1u<<m->controls);u++)
                    next[net->next[i][u]]|=bit(net->next[j][u]);
            }
        }
        for (unsigned i=0;i<net->count;i++) {
            Part *g=&net->part[i];
            if (g->depth==UNBOUNDED && !(differ&g->mask)) {
                g->depth=h;
                if (h<=m->capacity && h>net->depth) net->depth=h;
            }
        }
        if (!memcmp(pair,next,sizeof pair)) break;
        memcpy(pair,next,sizeof pair);
    }
}

static const char *joint(const Model *m,const Proof *p)
{
    if (m->readings) return "external evidence can couple components";
    if (p->branching) return "a shared branch needs a joint witness";
    if (m->initial&(m->initial-1)) return "uncertain initial state";
    return NULL;
}

Network *network_new(const Model *m,const Proof *p)
{
    if (joint(m,p)) return NULL;
    CHECK(m->bits && m->bits<=REGISTERS && m->controls<=CONTROLS);
    Network *net=calloc(1,sizeof *net);
    CHECK(net);
    net->model=m;
    net->initial=__builtin_ctzll(m->initial);
    net->words=(m->lanes+63)/64;
    for (unsigned i=0;i<(1u<<m->bits);i++)
        for (unsigned u=0;u<(1u<<m->controls);u++) net->next[i][u]=__builtin_ctzll(m->post[i][u]);
    components(net);
    messages(net);
    horizons(net);
    if (net->depth) {
        net->log=calloc(net->depth,sizeof *net->log);
        CHECK(net->log);
    }
    return net;
}

void network_explain(const Model *m,const Proof *p,FILE *out)
{
    const char *why=joint(m,p);
    if (why) { fprintf(out,"composition=joint (%s)\n",why); return; }
    Network *net=network_new(m,p);
    fprintf(out,"composition=%u groups history=%u\n",net->count,net->depth);
    for (unsigned i=0;i<net->count;i++) {
        Part *g=&net->part[i];
        fprintf(out,"group %u:",i);
        for (unsigned j=0;j<m->bits;j++) if (g->mask&(1u<<j))
            fprintf(out," %s",m->before[j].name);
        if (g->depth==UNBOUNDED) fputs(" replay=never",out);
        else fprintf(out," replay=%u",g->depth);
        fputs(" requests=",out);
        for (unsigned j=0;j<m->outputs;j++) if (net->uses[j]&g->mask)
            fprintf(out," %s",m->observe[j].name);
        fputc('\n',out);
        for (unsigned j=0;j<i;j++) if (g->upstream&(1u<<j))
            fprintf(out,"  from group %u: %u message classes\n",j,net->part[j].classes[i]);
    }
    for (unsigned i=0;i<m->bits;i++) if (!(net->relevant&(1u<<i)))
        fprintf(out,"unused register %s\n",m->before[i].name);
    network_free(net);
}

static void release_part(Part *g)
{
    free(g->value);
    free(g->dirty);
    g->value=NULL;
    g->dirty=NULL;
    g->pending=0;
}

void network_free(Network *net)
{
    for (unsigned i=0;i<net->count;i++) release_part(&net->part[i]);
    for (unsigned j=0;j<net->depth;j++) free(net->log[j].patch);
    free(net->log);
    free(net);
}

size_t network_overhead(void) { return sizeof(Network); }
unsigned network_history(const Network *net) { return net->used; }

size_t network_bytes(const Network *net)
{
    size_t n=net->depth*sizeof(Command)+net->patches*sizeof(Patch);
    for (unsigned i=0;i<net->count;i++) if (net->part[i].value)
        n+=net->model->lanes+net->words*sizeof(uint64_t);
    return n;
}

static unsigned query(const Network *net,unsigned fields)
{
    unsigned mask=0;
    for (unsigned i=0;i<net->model->outputs;i++) if (fields&(1u<<i)) mask|=net->uses[i];
    return mask;
}

static void record(Network *net,const Request *in)
{
    if (!net->depth) return;
    Command *s=&net->log[net->head];
    net->patches-=s->count;
    free(s->patch);
    *s=(Command){.base=in->base,.count=in->count};
    if (in->count) {
        s->patch=malloc(in->count*sizeof *s->patch);
        CHECK(s->patch);
        memcpy(s->patch,in->patch,in->count*sizeof *s->patch);
        net->patches+=in->count;
    }
    net->head=(net->head+1)%net->depth;
    if (net->used<net->depth) net->used++;
}

static unsigned reconstruct(const Network *net,unsigned lane,unsigned h,Frame *f)
{
    unsigned x=net->initial;
    if (h>net->used) h=net->used;
    for (unsigned k=h;k>0;k--) {
        const Command *s=&net->log[(net->head+net->depth-k)%net->depth];
        unsigned a=0,b=s->count;
        while (a<b) {
            unsigned mid=(a+b)/2;
            if (s->patch[mid].lane<lane) a=mid+1;
            else b=mid;
        }
        unsigned u=a<s->count && s->patch[a].lane==lane ? s->patch[a].symbol:s->base;
        x=net->next[x][u];
        f->transitions++;
    }
    f->restored++;
    return x;
}

uint64_t network_read(Network *net,unsigned lane,Frame *f)
{
    unsigned x=0, h=0, cold=0, required=query(net,f->fields);
    for (unsigned i=0;i<net->count;i++) {
        Part *g=&net->part[i];
        if (!(g->mask&required)) continue;
        if (g->value) x|=g->value[lane];
        else {
            cold|=g->mask;
            if (g->depth>h) h=g->depth;
        }
    }
    if (cold) {
        CHECK(!f->tick || h<=net->depth);
        x|=reconstruct(net,lane,h,f)&cold;
    }
    return bit(net->model->value[x]&f->fields);
}

static void mark(Part *g,unsigned lane)
{
    uint64_t mask=bit(lane%64);
    if (!(g->dirty[lane/64]&mask)) { g->dirty[lane/64]|=mask; g->pending++; }
}

static void restore(Network *net,Part *g,Frame *f)
{
    f->promoted+=net->model->lanes;
    g->value=malloc(net->model->lanes);
    g->dirty=calloc(net->words,sizeof *g->dirty);
    CHECK(g->value && g->dirty);
    g->previous=LETTERS;
    for (unsigned i=0;i<net->model->lanes;i++)
        g->value[i]=(f->tick ? reconstruct(net,i,g->depth,f):net->initial)&g->mask;
}

/* Consumers run before their suppliers. They read the previous tuple
 * before any supplier can replace it. Messages mark work for next tick. */
static void advance_part(Network *net,unsigned id,const Request *in,Frame *f)
{
    Part *g=&net->part[id];
    unsigned n=net->model->lanes;
    bool sparse=g->previous==(in->base&g->inputs) && 4*(g->pending+in->count)<n;
    if (sparse) for (unsigned i=0;i<in->count;i++) mark(g,in->patch[i].lane);
    unsigned j=0;
    g->pending=0;
    for (unsigned w=0;w<net->words;w++) {
        unsigned left=n-64*w;
        uint64_t lanes=sparse ? g->dirty[w]:left>=64 ? UINT64_MAX:bit(left)-1;
        g->dirty[w]=0;
        while (lanes) {
            unsigned lane=w*64+take_bit(&lanes), u=in->base, x=0;
            if (j<in->count && in->patch[j].lane==lane) u=in->patch[j++].symbol;
            unsigned parents=g->upstream;
            while (parents) {
                unsigned i=__builtin_ctz(parents);
                parents&=parents-1;
                Part *source=&net->part[i];
                x|=source->message[id][source->value[lane]];
            }
            uint8_t old=g->value[lane], y=net->next[x][u]&g->mask;
            g->value[lane]=y;
            f->transitions++;
            if (((u^in->base)&g->inputs)) mark(g,lane);
            if (old!=y) for (unsigned i=id;i<net->count;i++) {
                Part *to=&net->part[i];
                if (to->value && g->message[i][old]!=g->message[i][y]) mark(to,lane);
            }
        }
    }
    CHECK(j==in->count);
    g->previous=in->base&g->inputs;
    f->parts[sparse ? INCREMENTAL:CONTINUOUS]++;
}

void network_step(Network *net,const Request *in,unsigned demand,Frame *f)
{
    unsigned required=query(net,f->fields), active=0;
    for (unsigned i=net->count;i-->0;) {
        Part *g=&net->part[i];
        if ((active&(1u<<i)) || g->depth>net->depth ||
            ((g->mask&required) && (g->depth+1)*demand>=net->model->lanes))
            active|=g->upstream|(1u<<i);
    }
    for (unsigned i=0;i<net->count;i++) {
        Part *g=&net->part[i];
        if (!(active&(1u<<i))) {
            if (g->value) release_part(g);
            f->parts[DEFERRED]++;
        } else if (!g->value) restore(net,g,f);
    }
    for (unsigned i=net->count;i-->0;) if (net->part[i].value) advance_part(net,i,in,f);
    record(net,in);
    f->tick++;
}
