#include "authority.h"
#include "reference.h"

/* Enumerate all nonempty closed regions in the three-state universe.
 * The fourth state in the two-bit encoding has no outgoing edge. */
static unsigned regions(const Model *m)
{
    unsigned result=0;
    for (unsigned w=1;w<8;w++) {
        bool good=true;
        for (unsigned x=0;x<3;x++) if (w&(1u<<x))
            for (unsigned u=0;u<2;u++) if (!(w&m->post[x][u])) good=false;
        if (good) result|=w;
    }
    return result;
}

static void check_source(const char *file,bool possible)
{
    Model m;
    CHECK(compile_model(&m,file));
    Strategy s;
    CHECK(strategy(&m,&s)==possible);
    Reference *r=start_reference(&m);
    CHECK(r);
    stop_reference(r);
    if (possible) {
        CHECK(s.winning==12 && s.decision[2][0]==2 && s.decision[2][1]==3);
        CHECK(m.post[2][0]&1);
    } else {
        CHECK(!s.winning && s.round[2]==2);
        for (unsigned word=0;word<4096;word++) {
            uint64_t states=m.initial;
            for (unsigned i=0;i<12;i++) {
                uint64_t next=0;
                while (states) next|=m.post[take_bit(&states)][(word>>i)&1];
                CHECK(next);
                states=next;
            }
        }
    }
    free_model(&m);
}

void authority_checks(void)
{
    Model m={.bits=2,.controls=1,.initial=1};
    unsigned winners=0;
    for (unsigned code=0;code<(1u<<18);code++) {
        for (unsigned x=0;x<3;x++) for (unsigned u=0;u<2;u++)
            m.post[x][u]=(code>>(3*(2*x+u)))&7;
        Strategy s;
        bool legal=strategy(&m,&s);
        CHECK(s.winning==regions(&m) && legal==!!(s.winning&1));
        winners+=__builtin_popcountll(s.winning);
        for (unsigned x=0;x<3;x++) {
            if (s.winning&bit(x)) {
                for (unsigned u=0;u<2;u++)
                    CHECK(bit(s.decision[x][u])&m.post[x][u]&s.winning);
            } else {
                uint64_t post=m.post[x][s.obstacle[x]];
                CHECK(s.round[x]>0);
                while (post) {
                    unsigned y=take_bit(&post);
                    CHECK(s.round[y]>0 && s.round[y]<s.round[x]);
                }
            }
        }
    }
    CHECK(winners==499107);
    check_source("proto/plan/examples/authority.quad",true);
    check_source("proto/plan/examples/guess.quad",false);
    printf("Authority: %u of 786432 starts have a causal strategy, future guesses refused\n",winners);
}
