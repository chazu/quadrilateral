#include "lab.h"

int main(void)
{
    Relation r;
    check_logic();
    check_relation(&r);
    check_commits(&r);
    check_deltas();
    check_fidelity(&r);
    return 0;
}
