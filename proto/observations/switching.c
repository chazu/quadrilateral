#include "history.h"

/* Each entry in a table gives the new value for one old state. Two
 * tables represent two regimes. A known mode chooses one table on both
 * paths. Hidden modes allow the paths to make different choices. */
enum { FOREVER=100 };
typedef struct { unsigned next[4]; } Table;

static Table unpack(unsigned code)
{
    Table t;
    for (unsigned i=0;i<4;i++) t.next[i]=(code>>(2*i))&3;
    return t;
}

/* Start with distinguishable endpoints and follow pairs backwards.
 * Each remaining pair can begin a common log ending in disagreement. */
static unsigned depth(Table a,Table b,bool hidden,bool seen)
{
    Table t[]={a,b};
    unsigned allowed=0, bad=0, post[16]={0};
    for (unsigned x=0;x<4;x++) for (unsigned y=0;y<4;y++) {
        unsigned p=x*4+y;
        if (seen && x/2!=y/2) continue;
        allowed|=1u<<p;
        if (x!=y) bad|=1u<<p;
        for (unsigned i=0;i<2;i++) for (unsigned j=0;j<2;j++)
            if (hidden || i==j) post[p]|=1u<<(4*t[i].next[x]+t[j].next[y]);
    }
    /* A path of 16 edges repeats a pair. A path of any shorter length
     * ending in disagreement is then possible by taking a suffix. */
    for (unsigned h=0;h<=16;h++) {
        if (!bad) return h;
        unsigned prev=0;
        for (unsigned p=0;p<16;p++) if (post[p]&bad) prev|=1u<<p;
        bad=prev&allowed;
    }
    return FOREVER;
}

static unsigned image(Table t,unsigned set)
{
    unsigned out=0;
    for (unsigned x=0;x<4;x++) if (set&(1u<<x)) out|=1u<<t.next[x];
    return out;
}

/* Independent forward oracle. Each bit of the family names an entire
 * candidate set. Deliberately keep no downward closure. */
static unsigned oracle(Table a,Table b,bool hidden,bool seen)
{
    unsigned family=seen ? (1u<<3)|(1u<<12):1u<<15;
    for (unsigned h=0;h<=16;h++) {
        unsigned next=0;
        bool multiple=false;
        for (unsigned s=1;s<16;s++) if (family&(1u<<s)) {
            multiple|=!!(s&(s-1));
            unsigned sets[]={image(a,s),image(b,s)};
            for (unsigned i=0;i<2;i++) {
                unsigned p=hidden ? sets[0]|sets[1]:sets[i];
                if (seen) next|=(1u<<(p&3))|(1u<<(p&12));
                else next|=1u<<p;
            }
        }
        if (!multiple) return h;
        family=next;
    }
    return FOREVER;
}

static void arbitrary(void)
{
    /* A shifts toward bit zero. B shifts the other way. */
    Table a={{0,0,1,1}}, b={{0,2,0,2}};
    CHECK(depth(a,a,false,false)==2 && depth(b,b,false,false)==2);
    CHECK(depth(a,b,false,false)==FOREVER && depth(a,b,false,true)==1);
    /* With a two-step minimum residence, A B remains possible at a
     * clipped window but every length-three run contains AA or BB. */
    CHECK(image(b,image(a,15))==5);
    for (unsigned word=0;word<8;word++) if (word!=2 && word!=5) {
        unsigned s=15;
        for (unsigned i=0;i<3;i++) s=image((word>>i)&1 ? b:a,s);
        CHECK(s==1);
    }
    for (unsigned seen=0;seen<2;seen++) {
        unsigned individual=0,joint=0,unlabelled=0,longer=0,max=0;
        for (unsigned i=0;i<256;i++) for (unsigned j=0;j<256;j++) {
            Table x=unpack(i),y=unpack(j);
            unsigned u=depth(x,x,false,seen),v=depth(y,y,false,seen);
            unsigned h=depth(x,y,false,seen), k=depth(x,y,true,seen);
            CHECK(h==oracle(x,y,false,seen) && k==oracle(x,y,true,seen));
            CHECK(h>=u && h>=v && h<=k);
            individual+=u<FOREVER && v<FOREVER;
            joint+=h<FOREVER;
            unlabelled+=k<FOREVER;
            longer+=h<FOREVER && h>u && h>v;
            if (h<FOREVER && h>max) max=h;
        }
        CHECK(individual==(seen ? 36864u:4096u) && joint==(seen ? 35712u:1840u));
        CHECK(unlabelled==(seen ? 9512u:568u) && longer==(seen ? 0u:480u));
        printf("Switch seen=%u both=%u joint=%u hidden=%u longer=%u max=%u\n",
               seen,individual,joint,unlabelled,longer,max);
    }
}

/* Three coordinates. The high coordinate is visible. Track possible
 * differences in the two private coordinates after each observation. */
static unsigned differences(const unsigned *a,const unsigned *b,bool span)
{
    unsigned s=15;
    for (unsigned h=0;h<=4;h++) {
        if (s==1) return h;
        unsigned t=0;
        for (unsigned x=0;x<4;x++) if (s&(1u<<x)) t|=(1u<<a[x])|(1u<<b[x]);
        t&=15;
        if (span && (t==7 || t==11 || t==13)) t=15;
        CHECK(!(t&~s));
        if (t==s) return FOREVER;
        s=t;
    }
    CHECK(0);
    return FOREVER;
}

/* Check by executing every mode word up to depth three on every
 * starting state. The two paths must share their full reading trace. */
static unsigned traces(const unsigned *a,const unsigned *b)
{
    for (unsigned h=1;h<=3;h++) {
        bool ok=true;
        for (unsigned w=0;w<(1u<<h);w++) {
            unsigned group[16]={0};
            for (unsigned x=0;x<8;x++) {
                unsigned y=x, log=x>>2;
                for (unsigned i=0;i<h;i++) {
                    y=((w>>i)&1 ? b:a)[y&3];
                    log=log*2+(y>>2);
                }
                group[log]|=1u<<y;
                if (group[log]&(group[log]-1)) ok=false;
            }
        }
        if (ok) return h;
    }
    return FOREVER;
}

void switching(void)
{
    arbitrary();
    unsigned law[64][4];
    switch_laws(law);
    unsigned finite=0,lost=0,late=0;
    for (unsigned i=0;i<64;i++) for (unsigned j=0;j<64;j++) {
        unsigned h=differences(law[i],law[j],false);
        unsigned s=differences(law[i],law[j],true);
        CHECK(h==traces(law[i],law[j]) && s>=h);
        finite+=h<FOREVER;
        lost+=h<FOREVER && s==FOREVER;
        late+=s<FOREVER && s>h;
    }
    /* A(1)=0,A(2)=1. B(1)=4,B(2)=3. The spurious difference 2
     * appears when the separate possibilities 1 and 3 are combined. */
    CHECK(differences(law[8],law[28],false)==3);
    CHECK(differences(law[8],law[28],true)==FOREVER);
    CHECK(finite==1450 && lost==336 && !late);
    printf("Switch linear: %u/4096 finite, one span missed %u, late %u\n",finite,lost,late);
}
