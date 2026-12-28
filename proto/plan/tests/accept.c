#include "reference.h"
void proof_checks(void);
void generated_sources(void);
void time_checks(void);
void fidelity_checks(void);
void authority_checks(void);
void parallel_checks(void);
void component_checks(void);
void field_checks(const Model *m,const Proof *p);

static uint32_t draw(uint32_t *s)
{
    *s^=*s<<13;
    *s^=*s>>17;
    *s^=*s<<5;
    return *s;
}

static Frame apply(Engine *e,Reference *ref,Request in)
{
    Frame f;
    char why[128];
    CHECK(execute(e,&in,&f,why,sizeof why));
    compare_reference(ref,&in,e,&f);
    return f;
}

static unsigned stress(const char *file)
{
    Model m;
    Proof p;
    CHECK(compile_model(&m,file) && analyze(&m,&p));
    field_checks(&m,&p);
    unsigned tests=0;
    const unsigned sizes[]={1,7,63,64,65,257};
    for (unsigned size=0;size<sizeof sizes/sizeof *sizes;size++) {
        m.lanes=sizes[size];
        for (Policy mode=AUTO;mode<POLICIES;mode++) {
            Engine *e=start_engine(&m,&p,mode);
            if (!e) { CHECK(mode==DEFERRED && p.blocked); continue; }
            Reference *ref=start_reference(&m);
            CHECK(ref);
            unsigned state[257];
            uint32_t seed=9837;
            for (unsigned i=0;i<m.lanes;i++) {
                uint64_t x=m.initial;
                state[i]=take_bit(&x);
            }
            for (unsigned t=0;t<256;t++) {
                Patch patch[257];
                Request in={.patch=patch};
                if (t%13==1) {
                    in.fields=1+draw(&seed)%p.fields;
                } else if (t%3==0) {
                    in.all=t%15==0;
                    if (!in.all && t%15!=3)
                        for (unsigned i=0;i<m.lanes;i++)
                            if (!(draw(&seed)%(t%15==6 ? 2:31))) patch[in.count++]=(Patch){i,0};
                } else {
                    in.step=true;
                    unsigned u=t%16<8 ? 0:draw(&seed)%(1u<<m.controls);
                    unsigned base=0;
                    for (unsigned i=0;i<m.lanes;i++) {
                        unsigned command=draw(&seed)%7 ? u:draw(&seed)%(1u<<m.controls);
                        uint64_t choices=m.post[state[i]][command];
                        unsigned skip=draw(&seed)%__builtin_popcountll(choices);
                        for (unsigned k=0;k<skip;k++) take_bit(&choices);
                        state[i]=take_bit(&choices);
                        unsigned a=command|(m.reading[state[i]]<<m.controls);
                        if (!i) base=a;
                        if (a!=base || t%11==0) patch[in.count++]=(Patch){i,a};
                    }
                    in.base=base;
                }
                Frame f=apply(e,ref,in);
                CHECK(f.revision==t+1);
                if (mode==AUTO) CHECK(retained(e)<=2*(m.lanes+8*((m.lanes+63)/64)));
                tests++;
            }
            stop_reference(ref);
            stop_engine(e);
        }
    }
    free_model(&m);
    return tests;
}

static void refusal(void)
{
    Model m;
    Proof p;
    CHECK(compile_model(&m,"proto/plan/examples/rotation.quad") && analyze(&m,&p));
    CHECK(p.conditional && p.recovery==2);
    for (Policy mode=AUTO;mode<POLICIES;mode++) {
        Engine *e=start_engine(&m,&p,mode);
        Reference *ref=start_reference(&m);
        CHECK(e && ref);
        apply(e,ref,(Request){.all=true});
        Request zero={.step=true};
        apply(e,ref,zero);
        Frame f=apply(e,ref,zero);
        unsigned n;
        const Row *before=current_view(e,&n);
        CHECK(n==16 && f.tick==2);
        Row saved[16];
        memcpy(saved,before,sizeof saved);
        /* Only the last reading contradicts history. The default
         * would otherwise change the earlier lanes on this step. */
        Patch last={15,3};
        Request bad={.step=true,.base=1,.count=1,.patch=&last};
        char why[128];
        CHECK(!execute(e,&bad,&f,why,sizeof why) && strstr(why,"lane 15"));
        CHECK(!memcmp(current_view(e,&n),saved,sizeof saved));
        f=apply(e,ref,zero);
        CHECK(f.tick==3 && f.revision==4 && !f.count);
        f=apply(e,ref,zero);
        CHECK(!f.count);
        stop_reference(ref);
        stop_engine(e);
    }
    free_model(&m);
}

static void pressure(void)
{
    Model m;
    Proof p;
    CHECK(compile_model(&m,"proto/plan/examples/shift.quad") && analyze(&m,&p));
    CHECK(p.recovery==3 && !p.blocked);
    /* Headers alone fit this population. One packed record does not. */
    Engine *forced=start_engine(&m,&p,DEFERRED);
    size_t header=retained(forced);
    stop_engine(forced);
    CHECK(header>=28 && header<=72);
    m.lanes=(unsigned)header-8;
    Engine *e=start_engine(&m,&p,AUTO);
    Reference *ref=start_reference(&m);
    CHECK(e && ref);
    Patch patch[20];
    for (unsigned i=0;i<20;i++) patch[i]=(Patch){i,1};
    apply(e,ref,(Request){.patch=patch,.count=1});
    Request step={.step=true,.base=1};
    for (unsigned i=0;i<5;i++) CHECK(apply(e,ref,step).policy==DEFERRED);
    Frame f=apply(e,ref,(Request){.step=true,.patch=patch,.count=20});
    CHECK(f.policy==CONTINUOUS && f.restored==m.lanes && !strcmp(f.reason,"log-budget"));
    for (unsigned i=1;i<=6;i++) {
        step.base=i%2;
        f=apply(e,ref,step);
        if (i<p.recovery) CHECK(f.policy!=DEFERRED);
    }
    CHECK(f.policy==DEFERRED);
    f=apply(e,ref,(Request){.all=true});
    CHECK(f.restored==m.lanes && f.policy==CONTINUOUS);
    f=apply(e,ref,step);
    CHECK(!f.restored);
    /* Temporary sparse demand cannot repay one full recovery. */
    for (unsigned i=0;i<40;i++) {
        apply(e,ref,(Request){.patch=patch,.count=1});
        f=apply(e,ref,(Request){.step=true,.base=1});
        CHECK(f.policy!=DEFERRED);
        f=apply(e,ref,(Request){.all=true});
        CHECK(!f.restored);
        apply(e,ref,(Request){.step=true});
    }
    stop_reference(ref);
    stop_engine(e);
    free_model(&m);
}

int main(void)
{
    time_checks();
    fidelity_checks();
    authority_checks();
    parallel_checks();
    generated_sources();
    component_checks();
    proof_checks();
    refusal();
    pressure();
    const char *files[]={"shift","rules","coupled","feedback","ports","guard","constant","checked","identified","rotation","correlation","persistent"};
    unsigned revisions=0;
    for (unsigned j=0;j<sizeof files/sizeof *files;j++) {
        char name[96];
        snprintf(name,sizeof name,"proto/plan/examples/%s.quad",files[j]);
        revisions+=stress(name);
    }
    printf("Planner execution: %u stress revisions, atomic refusal and history refill passed\n",revisions);
    return 0;
}
