#include "kernels.h"

/* The kernel heat (see kernels.h). */

enum { C_HOT, C_COLD, C_CONDUCTANCE, C_POWER, C_NSLOTS };

static const QkSlot conduction_slots[C_NSLOTS] = {
    [C_HOT]         = { "hot.temperature",  QK_IN,  "K",   0, { Q_NINF, Q_INF } },
    [C_COLD]        = { "cold.temperature", QK_IN,  "K",   0, { Q_NINF, Q_INF } },
    [C_CONDUCTANCE] = { "conductance",      QK_IN,  "W/K", 0, { Q_NINF, Q_INF } },
    [C_POWER]       = { "power",            QK_OUT, "W",   0, { Q_NINF, Q_INF } },
};

static const char *const conduction_laws[] = { "flow" };

/* power = conductance * (hot.temperature - cold.temperature), for each row. The arithmetic of ranges rounds
 * each bound outward, so the result contains each value of the law. */
static void conduction(const QkTable *t)
{
    const QDecIv *hot = t->in[C_HOT], *cold = t->in[C_COLD], *g = t->in[C_CONDUCTANCE];
    QDecIv *power = t->out[C_POWER];
    for (uint32_t r = 0; r < t->n; r++) power[r] = qd_mul(g[r], qd_sub(hot[r], cold[r]));
}

enum { S_ENERGY, S_CAPACITY, S_TEMPERATURE, S_NSLOTS };

static const QkSlot storage_slots[S_NSLOTS] = {
    [S_ENERGY]      = { "energy",      QK_IN,  "J",   0, { Q_NINF, Q_INF } },
    [S_CAPACITY]    = { "capacity",    QK_IN,  "J/K", 0, { Q_NINF, Q_INF } },
    [S_TEMPERATURE] = { "temperature", QK_OUT, "K",   0, { Q_NINF, Q_INF } },
};

static const char *const storage_laws[] = { "storage" };

/* temperature = energy / capacity, for each row. A capacity with 0 in its range gives no bound. */
static void storage(const QkTable *t)
{
    const QDecIv *energy = t->in[S_ENERGY], *capacity = t->in[S_CAPACITY];
    QDecIv *temperature = t->out[S_TEMPERATURE];
    for (uint32_t r = 0; r < t->n; r++) temperature[r] = qd_div(energy[r], capacity[r]);
}

static const QkOperation operations[] = {
    { "conduction", conduction_slots, C_NSLOTS, conduction_laws, 1, conduction },
    { "storage", storage_slots, S_NSLOTS, storage_laws, 1, storage },
};

/* The library of the kernel: kernels/heat.quad, as a C string that the build makes. */
static const char library[] =
#include "heat.quad.inc"
;

static const QkKernel heat = {
    .abi_version = QK_ABI_VERSION,
    .size = sizeof(QkKernel),
    .qr_version = QR_VERSION,
    .name = "heat",
    .flags = QK_RATES | QK_STATELESS | QK_PORTABLE,
    .ops = operations,
    .nops = sizeof operations / sizeof operations[0],
    .library = library,
};

const QkKernel *qk_heat(void) { return &heat; }

const QkKernel *const *qk_standard(size_t *n)
{
    static const QkKernel *const all[] = { &heat };
    *n = sizeof all / sizeof all[0];
    return all;
}
