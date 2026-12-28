#include "plan.h"

int main(int argc,char **argv)
{
    if (argc!=3 || strcmp(argv[1],"explain")) {
        fprintf(stderr,"usage: %s explain PROGRAM.quad\n",argv[0]);
        return 2;
    }
    Model m;
    Proof p;
    if (!compile_model(&m,argv[2])) return 1;
    bool ok=analyze(&m,&p);
    if (ok) explain(&m,&p,stdout);
    free_model(&m);
    return !ok;
}
