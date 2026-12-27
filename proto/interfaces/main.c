#include "shape.h"
#include "trajectory.h"

int main(int argc,char **argv)
{
    static const struct { const char *name; void (*run)(void); } cases[]={
        {"modes",modes}, {"cost",cost}, {"interior",interior}, {"trajectory",trajectory}, {"early",early}, {"indexed",indexed}, {"shape",shape}, {"joint",joint}, {"recursion",recursion}, {"primitives",primitives}, {"publication",publication}, {"operations",operations}, {"measure",measure}, {"delivery",delivery}, {"causal",causal}, {"composition",composition}
    };
    bool ran=false;
    for (unsigned i=0;i<sizeof cases/sizeof *cases;i++)
        if (argc==1 || (argc==2 && !strcmp(argv[1],cases[i].name))) {
            cases[i].run();
            ran=true;
        }
    if (!ran) fprintf(stderr,"Expected one experiment name or none\n");
    return !ran;
}
