#include "engine.h"

static unsigned draw(uint32_t *seed)
{
    *seed=*seed*1664525u+1013904223u;
    return *seed>>8;
}

/* Compare random wiring and owner partitions to a flat current state.
 * This test bypasses both the projection compiler and the belief oracle. */
void component_checks(void)
{
    enum { N=75 };
    uint32_t seed=719;
    unsigned mixed=0;
    for (unsigned k=0;k<256;k++) {
        Model m={.lanes=N,.bits=4,.controls=2,.outputs=3,.capacity=k%6};
        QiCell cells[4]={0};
        QIr ir={.cells=cells,.ncells=4};
        m.ir=&ir;
        unsigned link[4],bits[4],op[4];
        for (unsigned i=0;i<4;i++) {
            m.before[i].cell=i;
            cells[i].phen=draw(&seed)%4;
            link[i]=draw(&seed)%4;
            bits[i]=draw(&seed)%6;
            op[i]=draw(&seed)%16;
        }
        unsigned initial=draw(&seed)%16;
        m.initial=bit(initial);
        m.filter[0]=65535;
        uint8_t truth[16][4];
        for (unsigned x=0;x<16;x++) {
            m.value[x]=(x&3)|(((x>>2)^(x>>3))&1)*4;
            for (unsigned u=0;u<4;u++) {
                unsigned next=0;
                for (unsigned i=0;i<4;i++) {
                    unsigned a=(x>>link[i])&1,b=((x+16*u)>>bits[i])&1;
                    next|=((op[i]>>(2*a+b))&1)<<i;
                }
                m.post[x][u]=bit(next);
                truth[x][u]=next;
            }
        }
        Proof p;
        CHECK(analyze(&m,&p));
        Engine *e=start_engine(&m,&p,COMPOSED);
        unsigned x[N];
        bool visible[N]={0};
        unsigned columns=7;
        for (unsigned i=0;i<N;i++) x[i]=initial;
        for (unsigned t=0;t<128;t++) {
            Patch list[N];
            Request in={.patch=list};
            if (t%13==0) {
                columns=in.fields=1+draw(&seed)%7;
            } else if (t%5==0) {
                for (unsigned i=0;i<N;i++) {
                    visible[i]=t%20==0 || !(draw(&seed)%25);
                    if (visible[i]) list[in.count++]=(Patch){i,0};
                }
            } else {
                in.step=true;
                in.base=t%8<5 ? 0:draw(&seed)%4;
                for (unsigned i=0;i<N;i++) {
                    unsigned u=draw(&seed)%29 ? in.base:draw(&seed)%4;
                    if (u!=in.base) list[in.count++]=(Patch){i,u};
                    x[i]=truth[x[i]][u];
                }
            }
            Frame f;
            char why[100];
            CHECK(execute(e,&in,&f,why,sizeof why));
            CHECK(f.policy==COMPOSED);
            mixed+=f.parts[DEFERRED] && (f.parts[CONTINUOUS] || f.parts[INCREMENTAL]);
            unsigned count=0,j=0;
            const Row *r=current_view(e,&count);
            for (unsigned i=0;i<N;i++) if (visible[i]) {
                CHECK(j<count && r[j].lane==i && r[j].tuples==bit(m.value[x[i]]&columns));
                j++;
            }
            CHECK(j==count);
        }
        stop_engine(e);
    }
    CHECK(mixed);
    printf("Composition: 256 networks, 32768 revisions, %u mixed live/replay steps\n",mixed);
}
