#include "rules.h"

/* Each of nine sources can settle a fact's presence or absence once.
 * A pending answer to a read is distinct from a settled unknown. */
enum { STORES=19683, ALL=SETS-1, YES=2, NO=1, OPEN=3 };
typedef struct {
    unsigned possible, total, worst, next;
} Decision;

typedef enum { CONNECTED, CYCLES, MISSING, UNIQUE } Test;
static unsigned bit(unsigned i) { return 1u<<i; }

static unsigned weight(unsigned mask)
{
    unsigned n=0;
    for (;mask;mask&=mask-1) n++;
    return n;
}

static unsigned output(const Rule *r,Test test,unsigned mask)
{
    if (test==UNIQUE) {
        Weights a={0};
        for (unsigned i=0;i<ARCS;i++) a.n[i]=(mask>>i)&1;
        return join_counts(r,a,a).n[2]==1 ? YES:NO;
    }
    unsigned result=close_rule(r,mask);
    if (test==CONNECTED) return result==ALL ? YES:NO;
    if (test==CYCLES) return (result&273)==273 ? YES:NO;
    return result&bit(2) ? NO:YES;
}

/* An independent path oracle. Every nonempty reachable pair in a
 * three-node graph has a witness of length at most three. */
static unsigned oracle(Test test,unsigned mask)
{
    unsigned links[3]={0};
    for (unsigned i=0;i<3;i++) links[i]=(mask>>(3*i))&7;
    if (test==UNIQUE) {
        unsigned paths=0;
        for (unsigned k=0;k<3;k++) paths+=!!(links[0]&bit(k)) && !!(links[k]&4);
        return paths==1 ? YES:NO;
    }
    for (unsigned k=0;k<3;k++) for (unsigned i=0;i<3;i++)
        if (links[i]&bit(k)) links[i]|=links[k];
    if (test==CONNECTED) return (links[0]&links[1]&links[2])==7 ? YES:NO;
    if (test==CYCLES) return (links[0]&1) && (links[1]&2) && (links[2]&4) ? YES:NO;
    return links[0]&4 ? NO:YES;
}

static unsigned encode(unsigned seen,unsigned value,const unsigned *power)
{
    unsigned code=0;
    for (unsigned i=0;i<ARCS;i++)
        code+=power[i]*((seen&bit(i)) ? ((value>>i)&1):2);
    return code;
}

static void analyze(const Rule *r,Test test,const char *name)
{
    unsigned answer[SETS], power[ARCS], pending[SETS]={0};
    power[0]=1;
    for (unsigned i=1;i<ARCS;i++) power[i]=3*power[i-1];
    for (unsigned mask=0;mask<SETS;mask++) {
        answer[mask]=output(r,test,mask);
        CHECK(answer[mask]==oracle(test,mask));
    }
    Decision *d=calloc(STORES,sizeof *d);
    CHECK(d);
    unsigned terminal=0, false_certificates=0;
    for (unsigned code=0;code<STORES;code++) {
        unsigned lower=0, free_bits=0;
        for (unsigned i=0,c=code;i<ARCS;i++,c/=3) {
            if (c%3==1) lower|=bit(i);
            if (c%3==2) free_bits|=bit(i);
        }
        Decision *q=&d[code];
        for (unsigned s=free_bits;;s=(s-1)&free_bits) {
            q->possible|=answer[lower|s];
            if (!s) break;
        }
        bool endpoints=answer[lower]==answer[lower|free_bits];
        if (test!=UNIQUE) CHECK(endpoints==(q->possible!=OPEN));
        false_certificates+=endpoints && q->possible==OPEN;
        if (q->possible!=OPEN) {
            terminal++;
            continue;
        }
        unsigned completions=bit(weight(free_bits));
        pending[ALL^free_bits]+=completions;
        q->total=UINT32_MAX;
        q->worst=ARCS+1;
        for (unsigned i=0;i<ARCS;i++) if (free_bits&bit(i)) {
            Decision l=d[code-2*power[i]], h=d[code-power[i]];
            CHECK((l.possible|h.possible)==q->possible);
            unsigned total=completions+l.total+h.total;
            if (total<q->total) { q->total=total; q->next=i; }
            unsigned worst=1+(l.worst>h.worst ? l.worst:h.worst);
            if (worst<q->worst) q->worst=worst;
        }
    }

    /* Fixed orders may also stop as soon as the answer is forced.
     * The number of assignments needing the next test depends only on
     * the subset already revealed, regardless of the order used. */
    unsigned fixed[SETS]={0}, first[SETS]={0};
    for (unsigned set=ALL;set-->0;) {
        fixed[set]=UINT32_MAX;
        for (unsigned i=0;i<ARCS;i++) if (!(set&bit(i))) {
            unsigned cost=pending[set]+fixed[set|bit(i)];
            if (cost<fixed[set]) { fixed[set]=cost; first[set]=i; }
        }
    }
    unsigned relevant=0;
    for (unsigned i=0;i<ARCS;i++) for (unsigned j=0;j<SETS;j++)
        if (answer[j]!=answer[j^bit(i)]) relevant|=bit(i);
    unsigned total[2]={0},early[2]={0};
    for (unsigned x=0;x<SETS;x++) for (unsigned adaptive=0;adaptive<2;adaptive++) {
        unsigned seen=0;
        for (;;) {
            Decision q=d[encode(seen,x,power)];
            if (q.possible!=OPEN) {
                CHECK(q.possible==answer[x]);
                total[adaptive]+=weight(seen);
                early[adaptive]+=weight(seen)<weight(relevant);
                break;
            }
            unsigned i=adaptive ? q.next:first[seen];
            CHECK(!(seen&bit(i)));
            seen|=bit(i);
        }
    }
    Decision start=d[STORES-1];
    CHECK(total[1]==start.total && total[0]==fixed[0] && start.total<=fixed[0]);
    CHECK((test==UNIQUE)==!!false_certificates);
    printf("Early %s: decided=%u invalid shortcuts=%u fixed=%u adaptive=%u "
           "worst=%u relevant=%u early=%u/%u\n",name,terminal,false_certificates,
           fixed[0],start.total,start.worst,weight(relevant),early[1],SETS);
    free(d);
}

void early(void)
{
    Front *f=programs(NULL);
    Rule reach,paths;
    CHECK(lower_rule(f,"reach",&reach) && lower_rule(f,"paths",&paths));
    qf_free(f);
    analyze(&reach,CONNECTED,"connected");
    analyze(&reach,CYCLES,"cycles");
    analyze(&reach,MISSING,"no-path");
    analyze(&paths,UNIQUE,"unique");
}
