#include "lab.h"

/* Three private states, two external commands, no reported choice.
 * Each group of three bits in the relation gives the possible successors. */
enum { LAWS=1<<18 };
static unsigned bit(unsigned i) { return 1u<<i; }

static unsigned post(unsigned law,unsigned x,unsigned u)
{
    return (law>>(6*x+3*u))&7;
}

/* Can every finite command word be explained after it is known?
 * Follow all possible witnesses. Failure reaches the empty set. */
static unsigned shortest(unsigned law,unsigned start)
{
    unsigned depth[8]={0}, queue[8]={bit(start)}, tail=1;
    depth[queue[0]]=1;
    for (unsigned i=0;i<tail;i++) for (unsigned u=0;u<2;u++) {
        unsigned s=queue[i], next=0;
        for (unsigned x=0;x<3;x++) if (s&bit(x)) next|=post(law,x,u);
        if (!next) return depth[s];
        if (!depth[next]) {
            depth[next]=depth[s]+1;
            queue[tail++]=next;
        }
    }
    return 0;
}

/* With full authority over the successor, keep states from which every
 * input admits some successor with the same guarantee. */
static unsigned viable(unsigned law)
{
    unsigned good=7;
    for (;;) {
        unsigned next=0;
        for (unsigned x=0;x<3;x++)
            if ((post(law,x,0)&good) && (post(law,x,1)&good)) next|=bit(x);
        CHECK(!(next&~good));
        if (next==good) return good;
        good=next;
    }
}

/* Independent certificates. Generate a deterministic choice for each
 * command in a closed region. Every larger relation admits the same policy. */
static void certify(uint8_t *table,unsigned set,unsigned choice,unsigned row)
{
    if (row==6) {
        table[choice]|=set;
        return;
    }
    if (set&bit(row/2)) {
        for (unsigned y=0;y<3;y++) if (set&bit(y))
            certify(table,set,choice|bit(3*row+y),row+1);
    } else certify(table,set,choice,row+1);
}

static void private_choices(void)
{
    uint8_t *witness=calloc(LAWS,sizeof *witness);
    CHECK(witness);
    for (unsigned s=1;s<8;s++) certify(witness,s,0,0);
    for (unsigned b=1;b<LAWS;b*=2) for (unsigned r=0;r<LAWS;r++)
        if (r&b) witness[r]|=witness[r^b];
    unsigned offline=0,online=0,longest=0;
    for (unsigned r=0;r<LAWS;r++) {
        unsigned good=viable(r);
        CHECK(witness[r]==good);
        for (unsigned x=0;x<3;x++) {
            unsigned h=shortest(r,x);
            if (h>longest) longest=h;
            CHECK(!h || !(good&bit(x)));
            offline+=!h;
            online+=!!(good&bit(x));
        }
    }
    free(witness);
    /* State 2 chooses the next command in advance. Each other state
     * permits just its matching command and can guess again. */
    unsigned guess=3u|(3u<<9)|(3u<<12)|(3u<<15);
    CHECK(!shortest(guess,2) && !viable(guess));
    CHECK(offline==503697 && online==499107 && longest==4);
    printf("Causality: %u starts, offline=%u online=%u gap=%u longest rejection=%u\n",
           3*LAWS,offline,online,offline-online,longest);
}

/* Two states. A row is (old,command,new,output). The evaluator chooses
 * the output. The environment chooses any compatible successor. */
static unsigned successors(unsigned law,unsigned x,unsigned u,unsigned e)
{
    unsigned r=law>>(8*x+4*u+e);
    return (r&1)|((r>>1)&2);
}

static unsigned exact_control(unsigned law,bool own_branch)
{
    unsigned good=3;
    for (;;) {
        unsigned next=0;
        for (unsigned x=0;x<2;x++) {
            bool ok=true;
            for (unsigned u=0;u<2;u++) {
                bool safe=false;
                for (unsigned e=0;e<2;e++) {
                    unsigned s=successors(law,x,u,e);
                    safe|=own_branch ? (s&good)!=0:s && !(s&~good);
                }
                ok&=safe;
            }
            if (ok) next|=bit(x);
        }
        if (next==good) return good;
        good=next;
    }
}

/* A belief is a nonempty set of possible current states. Unless every
 * member accepts the output, the evaluator could block a real execution. */
static unsigned blind_control(unsigned law)
{
    unsigned safe=14;
    for (;;) {
        unsigned next=0;
        for (unsigned s=1;s<=3;s++) {
            bool good=true;
            for (unsigned u=0;u<2;u++) {
                bool found=false;
                for (unsigned e=0;e<2;e++) {
                    unsigned dest=0;
                    bool total=true;
                    for (unsigned x=0;x<2;x++) if (s&bit(x)) {
                        unsigned post=successors(law,x,u,e);
                        total&=post!=0;
                        dest|=post;
                    }
                    found|=total && (safe&bit(dest));
                }
                good&=found;
            }
            if (good) next|=bit(s);
        }
        if (safe==next) return next;
        safe=next;
    }
}

/* Enumerate all positional policies on the three beliefs. Use the raw
 * row predicate to follow both commands until no new belief is reached. */
static bool works(unsigned law,unsigned start,unsigned policy)
{
    unsigned seen=0, todo=bit(start);
    while (todo) {
        unsigned s=1;
        while (!(todo&bit(s))) s++;
        seen|=bit(s);
        todo&=~bit(s);
        for (unsigned u=0;u<2;u++) {
            unsigned e=(policy>>(2*(s-1)+u))&1, sources=0, targets=0;
            for (unsigned x=0;x<2;x++) for (unsigned y=0;y<2;y++)
                if ((s&bit(x)) && (law&bit(8*x+4*u+2*y+e))) {
                    sources|=bit(x);
                    targets|=bit(y);
                }
            if (sources!=s) return false;
            todo|=bit(targets)&~seen;
        }
    }
    return true;
}

static void public_choices(void)
{
    unsigned fine=0, observed=0, hidden=0, memory=0, cold=0;
    for (unsigned r=0;r<65536;r++) {
        unsigned all=exact_control(r,true), exact=exact_control(r,false), belief=blind_control(r);
        CHECK(!(exact&~all));
        for (unsigned s=1;s<=3;s++) {
            bool constant=false, found=false;
            for (unsigned policy=0;policy<64;policy++) {
                if (!works(r,s,policy)) continue;
                found=true;
                constant|=policy==21*(policy&3);
            }
            CHECK(found==!!(belief&bit(s)));
            CHECK(!found || !(s&~exact));
            if (s==3) cold+=found;
            else {
                fine+=!!(s&all);
                observed+=!!(s&exact);
                hidden+=found;
                memory+=found && !constant;
            }
        }
    }
    /* The next state is the command. The output must report the old
     * state. One remembered bit suffices from a known initial state. */
    unsigned remember=bit(0)|bit(6)|bit(9)|bit(15);
    CHECK(blind_control(remember)==6);
    for (unsigned p=0;p<4;p++) CHECK(!works(remember,1,21*p));
    CHECK(fine==110178 && observed==104288 && hidden==94352 && memory==3168 && cold==42849);
    printf("Public choice: 131072 known starts, owns successor=%u sees state=%u "
           "history=%u need memory=%u cold=%u/65536\n",fine,observed,hidden,memory,cold);
}

void causal(void)
{
    private_choices();
    public_choices();
}
