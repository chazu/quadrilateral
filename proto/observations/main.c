#include "check.h"
#include "history.h"

int main(void)
{
    if (getenv("QUAD_SWITCH_ONLY")) { switching(); return 0; }
    if (getenv("QUAD_HISTORY_ONLY") || getenv("QUAD_RESTART_ONLY") || getenv("QUAD_AFFINE_ONLY")) {
        history(getenv("QUAD_HISTORY_BENCH")!=NULL);
        return 0;
    }
    if (getenv("QUAD_RECOVERY_ONLY")) { recovery(); return 0; }
    if (getenv("QUAD_MOVING_ONLY") || getenv("QUAD_INFER_ONLY")) {
        moving(getenv("QUAD_MOVING_BENCH")!=NULL);
        return 0;
    }
    dynamic(getenv("QUAD_DYNAMIC_BENCH")!=NULL);
    if (getenv("QUAD_DYNAMIC_ONLY") || getenv("QUAD_NONLINEAR_ONLY")) return 0;
    moving(false);
    relations();
    observers();
    limits();
    structures();
    recovery();
    history(false);
    switching();
    return 0;
}
