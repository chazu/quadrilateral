#include "fidelity.h"
#include "reference.h"

/* Propagate sets of endpoints grouped by whole input words. Six
 * unequal unordered pairs give an independent cutoff. If ambiguity
 * lasts that long a pair repeats and supplies an arbitrary prefix. */
static unsigned horizon(const Model *m,unsigned keep)
{
    unsigned family=1u<<15;
    for (unsigned h=0;h<=6;h++) {
        bool ambiguous=false;
        unsigned next=0;
        for (unsigned s=1;s<16;s++) if (family&(1u<<s)) {
            unsigned seen=0,image[2]={0};
            for (unsigned x=0;x<4;x++) if (s&(1u<<x)) {
                unsigned value=1u<<(x&keep);
                if (seen&value) ambiguous=true;
                seen|=value;
                for (unsigned u=0;u<2;u++) image[u]|=m->post[x][u];
            }
            next|=(1u<<image[0])|(1u<<image[1]);
        }
        if (!ambiguous) return h;
        family=next;
    }
    return UNBOUNDED;
}

static void sweep(void)
{
    Model m={.bits=2,.controls=1,.outputs=2,.initial=1,.capacity=6,.filter={15}};
    unsigned rejected=0,finite=0,persistent=0;
    for (unsigned code=0;code<65536;code++) {
        Fidelity f={.count=4};
        for (unsigned x=0;x<4;x++) {
            m.value[x]=x;
            f.item[x].keep=x;
            for (unsigned u=0;u<2;u++) m.post[x][u]=bit((code>>(x*4+u*2))&3);
        }
        CHECK(prove_fidelity(&m,&f));
        for (unsigned k=0;k<4;k++) {
            const Representation *r=&f.item[k];
            bool stable=true;
            for (unsigned x=0;x<4;x++) for (unsigned u=0;u<2;u++)
                if (((code>>(4*x+2*u))^(code>>(4*(x&k)+2*u)))&k) stable=false;
            CHECK(r->fields==k);
            if (!stable) {
                CHECK(r->blocked && !strcmp(r->blocked,"hidden-dependency"));
                rejected++;
            } else {
                CHECK(horizon(&m,k)==r->depth);
                if (r->depth==UNBOUNDED) { CHECK(r->blocked); persistent++; }
                else { CHECK(!r->blocked); finite++; }
            }
        }
    }
    printf("Fidelity: 262144 projections, hidden dependency=%u finite=%u persistent=%u\n",
           rejected,finite,persistent);
}

static void oscillate(void)
{
    Model m;
    Proof p;
    CHECK(compile_model(&m,"proto/plan/examples/fidelity.quad") && analyze(&m,&p));
    unsigned switched=0,promoted=0,revisions=0;
    for (unsigned n=1;n<=129;n+=16) {
        m.lanes=n;
        Engine *e=start_engine(&m,&p,AUTO);
        Reference *ref=start_reference(&m);
        CHECK(e && ref);
        for (unsigned i=0;i<256;i++) {
            Patch patch[129];
            Request in={.patch=patch};
            if (i%8==0) in.all=true;
            else if (i%8==2) in.fields=1;
            else if (i%8==4) in.fields=4;
            else if (i%8==6) in.fields=15;
            else if (i%16!=15) {
                in.step=true;
                in.base=(i/4)%2;
                for (unsigned j=0;j<n;j++) if ((j+i)%(i%4==1 ? 2:127)==0)
                    patch[in.count++]=(Patch){j,!in.base};
            }
            Frame f;
            char why[128];
            CHECK(execute(e,&in,&f,why,sizeof why));
            compare_reference(ref,&in,e,&f);
            CHECK(f.representation);
            if (f.previous_model!=f.representation) {
                switched++;
                CHECK(f.switch_bytes>retained(e) && f.map_work>=n);
                if (f.restored) { CHECK(f.restored==n); promoted++; }
            }
            revisions++;
        }
        stop_reference(ref);
        stop_engine(e);
    }
    free_model(&m);
    CHECK(promoted && switched>promoted);
    printf("Fidelity: %u revisions, %u switches, %u promotions, all fine states agree\n",
           revisions,switched,promoted);
}

void fidelity_checks(void)
{
    sweep();
    oscillate();
}
