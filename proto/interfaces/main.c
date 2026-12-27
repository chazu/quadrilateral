#include "shape.h"
#include "trajectory.h"

int main(int argc,char **argv)
{
    static const struct { const char *name; void (*run)(void); } cases[]={
        {"causal",causal}, {"composition",composition}, {"modes",modes},
        {"delivery",delivery}, {"measure",measure}, {"operations",operations},
        {"publication",publication}, {"cost",cost}, {"early",early},
        {"primitives",primitives}, {"recursion",recursion}, {"joint",joint},
        {"shape",shape}, {"indexed",indexed},
        {"trajectory",trajectory}, {"interior",interior}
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
