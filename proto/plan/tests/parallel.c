#include "parallel.h"

static void checked(const char *file,unsigned *accepted,unsigned *rejected)
{
    Model m;
    Proof p;
    CHECK(compile_model(&m,file) && analyze(&m,&p));
    m.lanes=131;
    for (Policy mode=AUTO;mode<POLICIES;mode++) {
        for (unsigned workers=2;workers<=5;workers++) {
            Team *t=team_new(&m,&p,mode,workers);
            Engine *serial=start_engine(&m,&p,CONTINUOUS);
            Reference *r=start_reference(&m);
            CHECK(t && serial && r);
            unsigned value=0;
            for (unsigned i=0;i<96;i++) {
                Patch patch[]={{0,0},{130,0}};
                Request in={.patch=patch};
                char why[160];
                Frame f,ref;
                if (i%6==0) in.all=true;
                else if (i%6==3) in.count=2;
                else {
                    in.step=true;
                    unsigned command=i%2;
                    value^=command;
                    in.base=command|(value<<1);
                    in.count=2;
                    patch[0].symbol=in.base;
                    patch[1].symbol=in.base^2;
                    CHECK(!team_execute(t,&in,&f,why,sizeof why));
                    CHECK(strstr(why,"reading"));
                    (*rejected)++;
                    patch[1].symbol=in.base;
                }
                CHECK(team_execute(t,&in,&f,why,sizeof why));
                CHECK(execute(serial,&in,&ref,why,sizeof why));
                compare_reference(r,&in,serial,&ref);
                compare_team(t,&f,serial,&ref,r);
                (*accepted)++;
            }
            team_free(t);
            stop_engine(serial);
            stop_reference(r);
        }
    }
    free_model(&m);
}

void parallel_checks(void)
{
    unsigned accepted=0,rejected=0;
    checked("proto/plan/examples/checked.quad",&accepted,&rejected);
    printf("Parallel: %u verified frames, %u last-partition refusals followed by successful retries\n",
           accepted,rejected);
}
