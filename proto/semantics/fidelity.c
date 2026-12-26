#include "lab.h"

/* A deterministic fine transducer, with x and the event trace public.
 * A block's output set consists of (event, successor block) pairs. */
typedef unsigned Set;
#define MEMBER(i) (1u << (i))
typedef struct { int id[STATES], count; } Partition;
typedef struct { Set outcomes[STATES][INPUTS]; } Quotient;

static int size(Set bits)
{
    int n = 0;
    for (; bits; bits &= bits-1) n++;
    return n;
}

static int label(Partition p, Outcome o, bool events)
{
    return 2*p.id[o.state] + (events && o.event);
}

static bool equivalent(const Relation *r, Partition p, int s, int t, bool events)
{
    if (p.id[s] != p.id[t]) return false;
    for (int u=0; u<INPUTS; u++)
        if (label(p,r->row[s][u],events) != label(p,r->row[t][u],events)) return false;
    return true;
}

/* Start from equality of public x and split until each input has one
 * common observation and successor class. No hardcoded phase test. */
static Partition refine(const Relation *r, Partition p, bool events)
{
    for (;;) {
        Partition next = {0};
        for (int s=0; s<STATES; s++) {
            int t = 0;
            while (t<s && !equivalent(r,p,s,t,events)) t++;
            next.id[s] = t == s ? next.count++ : next.id[t];
        }
        if (next.count == p.count) return next;
        REQUIRE(next.count > p.count);
        p = next;
    }
}

static Quotient project(const Relation *r, Partition p)
{
    Quotient q = {0};
    for (int s=0; s<STATES; s++) for (int u=0; u<INPUTS; u++)
        q.outcomes[p.id[s]][u] |= MEMBER(label(p,r->row[s][u],true));
    return q;
}

static bool covers(const Relation *r, Partition p, const Quotient *q, int limit)
{
    if (p.count >= STATES) return false;
    for (int s=0; s<STATES; s++) for (int u=0; u<INPUTS; u++) {
        Set options = q->outcomes[p.id[s]][u];
        if (size(options)>limit || !(options & MEMBER(label(p,r->row[s][u],true)))) return false;
    }
    return true;
}

static int reconstruct(Set witnesses, uint64_t seed, unsigned step)
{
    if (!witnesses) return -1;
    QRStream stream = qr_stream(seed,0,"reconstruct");
    QRCursor cursor = qr_cursor(&stream,step);
    int pick = (int)qr_below(&cursor,(uint64_t)size(witnesses));
    for (int s=0; s<STATES; s++) if ((witnesses & MEMBER(s)) && pick-- == 0) return s;
    return -1;
}

enum { DEPTH = 4 };
typedef struct { int inputs[DEPTH], labels[DEPTH]; unsigned valid, spurious; } History;

/* Replaying every initial state independently checks the incrementally
 * filtered witness set, including the silent tag. */
static Set replay(const Relation *r, Partition p, Set initial, History *h, int depth)
{
    Set found = 0;
    for (int s=0; s<STATES; s++) if (initial & MEMBER(s)) {
        int current = s, i = 0;
        for (; i<depth; i++) {
            Outcome o = r->row[current][h->inputs[i]];
            if (label(p,o,true) != h->labels[i]) break;
            current = o.state;
        }
        if (i == depth) found |= MEMBER(current);
    }
    return found;
}

static void histories(const Relation *r, Partition p, const Quotient *q, History *h,
                      int block, Set initial, Set witnesses, int depth)
{
    if (depth == DEPTH) return;
    for (int u=0; u<INPUTS; u++) for (int l=0; l<2*p.count; l++) {
        if (!(q->outcomes[block][u] & MEMBER(l))) continue;
        h->inputs[depth] = u;
        h->labels[depth] = l;
        Set next = 0;
        for (int s=0; s<STATES; s++) if (witnesses & MEMBER(s)) {
            Outcome o = r->row[s][u];
            if (label(p,o,true) == l) next |= MEMBER(o.state);
        }
        REQUIRE(next == replay(r,p,initial,h,depth+1));
        for (int seed=0; seed<4; seed++) {
            int chosen = reconstruct(next,seed,depth+1);
            REQUIRE(chosen == reconstruct(next,seed,depth+1));
            if (next) REQUIRE(chosen >= 0 && (next & MEMBER(chosen)) && p.id[chosen] == l/2);
            else REQUIRE(chosen == -1);
        }
        if (!next) { h->spurious++; continue; }
        h->valid++;
        histories(r,p,q,h,l/2,initial,next,depth+1);
    }
}

static History explore(const Relation *r, Partition p, const Quotient *q)
{
    History h = {0};
    for (int b=0; b<p.count; b++) {
        Set initial = 0;
        for (int s=0; s<STATES; s++) if (p.id[s] == b) initial |= MEMBER(s);
        histories(r,p,q,&h,b,initial,initial,0);
    }
    return h;
}

void check_fidelity(const Relation *r)
{
    Partition visible = {.count=3};
    for (int s=0; s<STATES; s++) visible.id[s] = s/4;
    Partition endpoints = refine(r,visible,false), exact = refine(r,visible,true);
    REQUIRE(endpoints.count == 3 && exact.count == 6);
    Quotient coarse = project(r,endpoints), precise = project(r,exact);
    REQUIRE(covers(r,endpoints,&coarse,2) && !covers(r,endpoints,&coarse,1));
    REQUIRE(covers(r,exact,&precise,1));

    /* Removing a possible event leaves overlap but violates enclosure.
     * Accepting every output violates the uncertainty budget. */
    Quotient broken = coarse;
    Set both = coarse.outcomes[1][3];
    REQUIRE(size(both) == 2);
    broken.outcomes[1][3] &= both-1;
    REQUIRE((broken.outcomes[1][3] & both) && !covers(r,endpoints,&broken,2));
    broken.outcomes[1][3] = (1u << (2*endpoints.count))-1;
    REQUIRE(!covers(r,endpoints,&broken,2));

    /* At x=1 the public endpoint stays fixed. Two consecutive elapsed
     * swaps each permit a pulse alone, but a pulse flips phase to zero. */
    History impossible = {.inputs={3,3}, .labels={3,3}};
    REQUIRE((both & MEMBER(3)) && !replay(r,endpoints,0xfu<<4,&impossible,2));
    History a = explore(r,endpoints,&coarse), b = explore(r,exact,&precise);
    REQUIRE(a.spurious && !b.spurious);
    printf("Fidelity: %d states -> %d endpoint blocks or %d trace blocks. Depth %d: "
           "%u valid coarse prefixes, %u impossible extensions, %u exact prefixes, %u impossible\n",
           STATES,endpoints.count,exact.count,DEPTH,a.valid,a.spurious,b.valid,b.spurious);
}
