#include "rules.h"
#include "projection.h"
#include "../observations/watch.h"

/* An alternative is a complete feasible reading of p,q,r. The joint
 * consumer sees signed changes to the set of alternatives. */
enum { READINGS=8, IDENTITY=(1<<0)|(1<<4)|(1<<8), ALL=SETS-1 };
typedef struct { unsigned must, may; } Range;
typedef struct {
    Plan plan;
    Rule paths, reach, advance;
    unsigned arc[MAX_WATCH], position[MAX_WATCH];
    QnCell cell[BOOL_CELLS];
    Projection *projection;
} Query;

static void compile(Query *q,Front *f,QIr *ir,QWorld *w)
{
    CHECK(compile_plan(f,ir,&q->plan) && q->plan.count==5);
    CHECK(lower_rule(f,"paths",&q->paths) && q->paths.mode==COUNTED);
    CHECK(lower_rule(f,"reach",&q->reach) && q->reach.mode==RECURSIVE);
    CHECK(lower_rule(f,"advance",&q->advance) && q->advance.mode==DELAYED);
    CHECK(ir->ncells<=BOOL_CELLS);
    uint64_t keep=0;
    for (unsigned i=0;i<q->plan.count;i++) {
        const Watch *watch=&q->plan.watch[i];
        CHECK(watch->mode==TRUTH && evidence(f,watch->key,&q->arc[i]));
        keep|=UINT64_C(1)<<watch->index;
    }
    unsigned n=0;
    for (unsigned i=0;i<ir->ncells;i++) {
        WORLD(qw_find(w,ir->cells[i].path,&q->cell[i]));
        if (!(keep&(UINT64_C(1)<<i))) continue;
        for (unsigned j=0;j<q->plan.count;j++) if (q->plan.watch[j].index==i)
            q->position[j]=n;
        n++;
    }
    CHECK(n==3);
    q->projection=project(ir,keep);
    CHECK(q->projection);
}

static Weights facts(const Query *q,unsigned row)
{
    Weights result={0};
    for (unsigned j=0;j<q->plan.count;j++) if (row&(1u<<q->position[j])) result.n[q->arc[j]]++;
    return result;
}

static Range summarize(const Query *q,unsigned previous,unsigned current)
{
    Range out={ALL,0};
    for (unsigned y=0;y<READINGS;y++) if (current&(1u<<y)) {
        unsigned base=presence(facts(q,y));
        if (!previous) {
            unsigned closed=close_rule(&q->reach,base);
            out.must&=closed;
            out.may|=closed;
        } else for (unsigned x=0;x<READINGS;x++) if (previous&(1u<<x)) {
            unsigned start=step_rule(&q->advance,IDENTITY,presence(facts(q,x)));
            unsigned end=step_rule(&q->advance,start,base);
            out.must&=end;
            out.may|=end;
        }
    }
    return out;
}

/* Direct oracle from independently chosen inputs. No access to the IR,
 * the unifier, the compiled rows, or the observer's belief. */
static unsigned support(unsigned row)
{
    bool p=row&1,q=row&2,r=row&4;
    return ((p||q)<<0)|(p<<1)|(q<<5)|(r<<7);
}

static unsigned path(unsigned a,unsigned b)
{
    unsigned out=0;
    for (unsigned i=0;i<3;i++) for (unsigned j=0;j<3;j++) for (unsigned k=0;k<3;k++)
        if ((a&(1u<<(3*i+j))) && (b&(1u<<(3*j+k)))) out|=1u<<(3*i+k);
    return out;
}

static Range oracle(unsigned old,unsigned now)
{
    Range truth={ALL,0};
    for (unsigned i=0;i<READINGS;i++) if (now&(1u<<i)) {
        unsigned base=support(i);
        if (!old) {
            /* Every reachable pair has a nonempty path of length <=3. */
            unsigned length2=path(base,base);
            unsigned closure=base|length2|path(length2,base);
            truth.must&=closure;
            truth.may|=closure;
        } else for (unsigned j=0;j<READINGS;j++) if (old&(1u<<j)) {
            unsigned mask=path(support(j),base);
            truth.must&=mask;
            truth.may|=mask;
        }
    }
    return truth;
}

static bool equal(Range a,Range b) { return a.must==b.must && a.may==b.may; }

static unsigned input(QWorld *w,unsigned code)
{
    unsigned p=code%3+1, g=code/3%3+1, r=code/9+1;
    WORLD(qw_input_set(w,"signals.p",p));
    WORLD(qw_input_set(w,"signals.gate",g));
    WORLD(qw_input_set(w,"signals.r",r));
    unsigned rows=0;
    for (unsigned x=0;x<2;x++) for (unsigned u=0;u<2;u++) for (unsigned y=0;y<2;y++)
        if ((p&(1u<<x)) && (g&(1u<<u)) && (r&(1u<<y))) rows|=1u<<(x+2*(x^u)+4*y);
    return rows;
}

typedef struct {
    View replica;
    Weights lower, upper;
    Range marginals, previous;
    unsigned alternatives, silent, loose, added, removed, steps, collapsed;
} Reader;

static void tell(Reader *r,unsigned i,Value v,int sign)
{
    if (v.tag==ABSENT) return;
    if (!strcmp(v.symbol,"true")) r->lower.n[i]+=sign;
    if (strcmp(v.symbol,"false")) r->upper.n[i]+=sign;
}

typedef struct { unsigned remove, add; uint64_t revision; } JointDelta;
typedef struct { Stream stream; unsigned prior; } Publisher;

static JointDelta publish(const Query *q,Publisher *pub)
{
    Stream *s=&pub->stream;
    uint8_t domains[BOOL_CELLS];
    for (unsigned i=0;i<q->plan.ir->ncells;i++) domains[i]=qn_base_set(qw_net(s->world),q->cell[i]);
    evaluate(q->projection,domains);
    unsigned next=0;
    for (unsigned j=0;j<READINGS;j++) {
        Answer a=answer(q->projection,j);
        CHECK(a.count<=1);
        if (a.count) next|=1u<<j;
    }
    JointDelta change={pub->prior&~next,next&~pub->prior,s->last.revision};
    pub->prior=next;
    return change;
}

static void receive(Reader *r,JointDelta d)
{
    CHECK(d.revision==r->replica.revision);
    CHECK((r->alternatives&d.remove)==d.remove && !(r->alternatives&d.add));
    r->removed+=!!d.remove;
    r->added+=!!d.add;
    r->alternatives=(r->alternatives&~d.remove)|d.add;
}

static unsigned live(const Query *q,Publisher *pub,Reader *r,unsigned code)
{
    Stream *s=&pub->stream;
    unsigned ref=input(s->world,code);
    Frame f=sample(s,false);
    CHECK(apply_frame(&r->replica,&f));
    unsigned old_lo=presence(r->lower), old_hi=presence(r->upper);
    for (unsigned j=0;j<f.count;j++) {
        unsigned i=q->arc[f.pair[j].key];
        tell(r,i,f.pair[j].remove,-1);
        tell(r,i,f.pair[j].add,1);
    }
    r->marginals.must=revise(&q->reach,old_lo,r->marginals.must,presence(r->lower)).after;
    r->marginals.may=revise(&q->reach,old_hi,r->marginals.may,presence(r->upper)).after;

    receive(r,publish(q,pub));
    CHECK(r->alternatives==ref && ref);
    Range current=summarize(q,0,r->alternatives);
    CHECK(equal(current,oracle(0,ref)));
    CHECK(!(r->marginals.must&~current.must) && !(current.may&~r->marginals.may));
    r->silent+=!f.count && !equal(current,r->previous);
    r->collapsed+=r->marginals.must==r->marginals.may;
    r->loose+=!equal(current,r->marginals);
    r->previous=current;
    r->steps++;
    return ref;
}

void joint(void)
{
    Front *f=programs(NULL);
    QIr *ir=qf_elaborate(f,NULL);
    if (!ir) diagnostics(f);
    CHECK(ir);
    QWorld *w;
    WORLD(qi_instantiate(ir,1,NULL,&w,NULL));
    WORLD(qw_run(w,0));
    Query q;
    compile(&q,f,ir,w);
    for (unsigned x=0;x<READINGS;x++) {
        Weights e=facts(&q,x), counted=join_counts(&q.paths,e,e);
        CHECK(presence(e)==support(x));
        CHECK(e.n[0]==(int)((x&1)+((x>>1)&1)));
        CHECK(presence(counted)==path(support(x),support(x)));
    }
    Publisher s={0};
    CHECK(subscribe(&s.stream,&q.plan,w));
    Reader r={.replica=s.stream.last};
    /* Unknown p, r=false. Changing gate changes no watched scalar. */
    live(&q,&s,&r,2);
    CHECK(!(r.previous.must&1) && (r.previous.may&4));
    live(&q,&s,&r,5);
    CHECK((r.previous.must&1) && !(r.previous.may&4) && r.silent==1);
    /* The temporal product below deliberately allows independent
     * inputs. Holding p fixed would invalidate that product. */
    CHECK(summarize(&q,r.alternatives,r.alternatives).may&4);
    for (unsigned x=0;x<READINGS;x++) if (r.alternatives&(1u<<x)) {
        unsigned same=presence(facts(&q,x));
        CHECK(!(step_rule(&q.advance,same,same)&4));
    }
    unsigned temporal=0;
    for (unsigned x=0;x<27;x++) for (unsigned y=0;y<27;y++) {
        unsigned first=live(&q,&s,&r,x), prior=r.alternatives;
        unsigned second=live(&q,&s,&r,y);
        CHECK(equal(summarize(&q,prior,r.alternatives),oracle(first,second)));
        temporal++;
    }
    CHECK(r.silent && r.loose);
    printf("Joint: revisions=%u loose=%u missed by scalar changes=%u additions=%u "
           "removals=%u two-step=%u gates=%u width=%u collapsed=%u\n",r.steps,r.loose,r.silent,
           r.added,r.removed,temporal,gates(q.projection),width(q.projection),r.collapsed);
    release(q.projection);
    qw_free(w);
    qi_free(ir);
    qf_free(f);
}
