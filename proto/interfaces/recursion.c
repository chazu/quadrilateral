#include "rules.h"

static unsigned bit(unsigned i) { return 1u<<i; }

/* Set interpretation of the same compiled compatibility table. */
static unsigned extend(const Rule *r,unsigned left,unsigned right)
{
    unsigned result=0;
    for (unsigned i=0;i<ARCS;i++) if (left&bit(i))
        for (unsigned j=0;j<ARCS;j++) if (right&bit(j)) result|=r->out[i][j];
    return result;
}

unsigned step_rule(const Rule *r,unsigned left,unsigned right)
{
    CHECK(r->mode==DELAYED);
    return extend(r,left,right);
}

static unsigned saturate(const Rule *r,unsigned kept,unsigned seed,unsigned base)
{
    unsigned frontier=seed&~kept;
    while (frontier) {
        kept|=frontier;
        frontier=extend(r,frontier,base)&~kept;
    }
    return kept;
}

unsigned close_rule(const Rule *r,unsigned base)
{
    CHECK(r->mode==RECURSIVE);
    return saturate(r,0,base,base);
}

/* Temporarily remove every old fact with any proof using a lost row.
 * Surviving facts seed new proofs, even for facts just removed. */
static unsigned repair(const Rule *r,unsigned base,unsigned closed,unsigned next,unsigned *lost)
{
    unsigned dropped=base&~next;
    unsigned seed=dropped|extend(r,closed,dropped);
    *lost=saturate(r,0,seed,base);
    CHECK(!(*lost&~closed));
    unsigned kept=closed&~*lost;
    unsigned fresh=next|extend(r,kept,*lost ? next:next&~base);
    return saturate(r,kept,fresh,next);
}

Difference revise(const Rule *r,unsigned base,unsigned closed,unsigned next)
{
    CHECK(r->mode==RECURSIVE && base<SETS && closed<SETS && next<SETS);
    unsigned lost;
    unsigned result=repair(r,base,closed,next,&lost);
    return (Difference){closed,result,closed&~result,result&~closed};
}

/* Independent graph closure on the nine possible facts. An edge
 * represents one application of the predicate written directly here. */
static unsigned reference(unsigned base,bool common)
{
    unsigned links[ARCS];
    for (unsigned i=0;i<ARCS;i++) {
        links[i]=bit(i);
        for (unsigned j=0;j<ARCS;j++) if (base&bit(j)) {
            if (common && i%3==j%3) links[i]|=bit(3*(i/3)+j/3);
            if (!common && i%3==j/3) links[i]|=bit(3*(i/3)+j%3);
        }
    }
    for (unsigned k=0;k<ARCS;k++) for (unsigned i=0;i<ARCS;i++)
        if (links[i]&bit(k)) links[i]|=links[k];
    unsigned out=0;
    for (unsigned i=0;i<ARCS;i++) if (base&bit(i)) out|=links[i];
    return out;
}

static void sweep(const Rule *r,bool common)
{
    unsigned expected[SETS];
    for (unsigned base=0;base<SETS;base++) {
        expected[base]=reference(base,common);
        CHECK(close_rule(r,base)==expected[base]);
    }
    unsigned rescued=0, cycle=0, unchanged=0, local=0;
    for (unsigned base=0;base<SETS;base++) for (unsigned next=0;next<SETS;next++) {
        unsigned old=expected[base], fresh=expected[next];
        unsigned lost=0;
        CHECK(repair(r,base,old,next,&lost)==fresh);
        Difference d=revise(r,base,old,next);
        CHECK(d.before==old && d.after==fresh && !(d.remove&d.add));
        CHECK((old&d.remove)==d.remove && !(old&d.add) && ((old&~d.remove)|d.add)==fresh);
        rescued+=(lost&fresh)!=0;
        local+=lost && (old&~lost);
        unchanged+=base!=next && old==fresh;
        if (!(next&~base)) {
            /* Wrong control. Repeatedly remove facts with zero local
             * support from the old answer. Cycles can support themselves. */
            unsigned stale=old;
            for (;;) {
                unsigned t=next|extend(r,stale,next);
                CHECK(!(t&~stale));
                if (t==stale) break;
                stale=t;
            }
            cycle+=stale!=fresh;
        }
    }
    CHECK(rescued && cycle && local);
    printf("Closure %s: %u replacements, surviving proofs=%u local=%u unchanged=%u circular errors=%u\n",
           common ? "related":"reach",SETS*SETS,rescued,local,unchanged,cycle);
}

static unsigned two_steps(unsigned a,unsigned b)
{
    unsigned result=0;
    for (unsigned x=0;x<3;x++) for (unsigned y=0;y<3;y++) for (unsigned z=0;z<3;z++)
        if ((a&bit(3*x+y)) && (b&bit(3*y+z))) result|=bit(3*x+z);
    return result;
}

void recursion(void)
{
    Front *f=programs(NULL);
    Rule reach,related,advance;
    CHECK(lower_rule(f,"reach",&reach) && reach.mode==RECURSIVE);
    CHECK(lower_rule(f,"related",&related) && related.mode==RECURSIVE);
    CHECK(lower_rule(f,"advance",&advance) && advance.mode==DELAYED);
    qf_free(f);
    CHECK(!memcmp(reach.out,advance.out,sizeof reach.out));
    sweep(&reach,false);
    sweep(&related,true);

    unsigned loop=bit(4), removed=bit(1), old=loop|removed;
    CHECK(close_rule(&reach,old)==old && (loop|extend(&reach,old,loop))==old);
    CHECK(revise(&reach,old,old,loop).after==loop);
    unsigned identity=bit(0)|bit(4)|bit(8), wrong=0;
    for (unsigned a=0;a<SETS;a++) {
        unsigned first=step_rule(&advance,identity,a);
        CHECK(first==a);
        wrong+=first!=close_rule(&reach,a);
        for (unsigned b=0;b<SETS;b++)
            CHECK(step_rule(&advance,first,b)==two_steps(a,b));
    }
    CHECK(wrong);
    printf("Delay: %u two-step words, %u first steps differ from instantaneous closure\n",
           SETS*SETS,wrong);
}
