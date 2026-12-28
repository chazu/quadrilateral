#ifndef QUAD_KERNELS_H
#define QUAD_KERNELS_H

/* Native kernels that come with Quadrilateral. */

#include "quad/kernel.h"

/* native.conduction: steady-state conduction through a wall between two
 * thermal ports, "hot" and "cold" (design section 9.2).
 *
 * Slots: hot.temperature, cold.temperature (IN, K), hot.capacity,
 * cold.capacity (IN, J/K), hot.energy, cold.energy (LINK, J, scale -3),
 * conductance (IN, W/K) and tolerance (IN, dimensionless, scale -9, in
 * (0, 1]). One conserved transfer, "heat", from hot.energy to cold.energy.
 *
 * Each step transfers conductance × (T_hot − T_cold) × step, from the
 * temperatures at the start of the step (explicit coupling, ADR 0009
 * section 9). The horizon makes the step at most `tolerance` times the time
 * constant of the two lumped capacities: C_h C_c / (G (C_h + C_c)). The
 * arithmetic is integer only, so the kernel is portable. */
const QkKernel *qk_conduction(void);
/* Two stock map contracts for declared representations. native.transfer
 * moves one dimensionless, scale-zero amount. native.project transfers
 * nothing, so it applies only when all outgoing stocks are zero. */
const QkKernel *qk_stock_transfer(void);
const QkKernel *qk_project(void);

/* The kernels of a room with n cells in a row, c0 .. c{n-1}. Each function
 * generates a contract for n and returns NULL for n outside 1..100000. Free
 * a generated kernel with qk_free after every world that uses it is freed.
 *
 * native.diffusion: an evolution kernel for the room's model. Slots:
 * c{i}.temperature (IN, K), c{i}.capacity (IN, J/K), c{i}.energy (STOCK, J,
 * scale -3), conductance (IN, W/K, between neighbours) and tolerance (IN, in
 * (0, 1]). Conserved transfers flow{i} from c{i} to c{i+1}. The step is
 * tolerance × C_min / (2G), inside the stability limit of explicit
 * diffusion.
 *
 * native.room.refine: a map kernel from an aggregate model to the n-cell
 * model. Slots: from.energy (STOCK), to.c{i}.energy (STOCK), to.c{i}.capacity
 * (IN) and spread (IN, K). Each cell gets the mean temperature, moved by a
 * seeded amount in [-spread, spread]. The last cell takes the remainder, so
 * the source ends at exactly zero.
 *
 * native.room.abstract: a map kernel from the n-cell model to the aggregate
 * model. Slots: from.c{i}.energy (STOCK) and to.energy (STOCK). It moves
 * every cell's energy into the one stock. */
QkKernel *qk_diffusion_new(unsigned n);
QkKernel *qk_refine_new(unsigned n);
QkKernel *qk_abstract_new(unsigned n);
void      qk_free(QkKernel *k);

/* native.rate: moves a stock at a rate that a slot gives (docs/adr/0020).
 * The front end generates one for each phenomenon that has interactions
 * with a rate, so source needs no kernel in C for a flow.
 *
 * The caller gives the slots. For each transfer it names the slot of the
 * rate (IN, or a STOCK of the phenomenon: a speed is the rate of a position),
 * the slot of the tolerance (IN), and the slots of the source
 * and of the sink (STOCK or LINK, or QK_NONE for one of them). The rate has
 * the dimension of the stock for each second. The tolerance has no dimension
 * and the scale -9, in (0, 1]. A transfer with a source and a sink is
 * conserved.
 *
 * Each step moves rate × step, from the rate at the start of the step
 * (explicit coupling, ADR 0009 section 9). The part of the amount that is
 * smaller than one quantum of the stock stays for the next step, so a small
 * rate loses nothing to rounding. The horizon keeps the change of the rate in
 * one step at about `tolerance` of the rate: the kernel measures how much the
 * rate changed since its last change, and assumes the same slope. The first
 * step is one tick, and a step is at most two times the time since the last
 * change. The kernel keeps that history for each transfer, so it is not
 * stateless: it gives save and restore. The arithmetic is integer only.
 *
 * A reaction (docs/adr/0021 section 7) is a set of transfers with one rate
 * slot, one tolerance slot, and a ratio slot for each transfer (IN). The
 * amount of the reaction in a step is rate × step, and each transfer moves
 * that amount times its ratio. The ratio has the dimension of its stock for
 * each unit of the reaction. Each transfer keeps the part of its amount that
 * is smaller than one quantum, so the transfers keep their ratios over a
 * run: the sum of a transfer differs from the sum of the reaction times the
 * ratio by less than one quantum of the stock, while the ratio is constant.
 *
 * qk_rate_new copies its arguments. NULL if a transfer names a slot that
 * does not fit. Free the kernel with qk_rate_free after every world that
 * uses it is freed, or give it to the world with qw_adopt_kernel. */
typedef struct {
    const char *name;
    uint32_t    rate, tolerance;   /* slot indices */
    uint32_t    from, to;          /* slot indices, or QK_NONE */
    uint32_t    ratio;             /* slot index of the ratio of a flow of a reaction, or QK_NONE */
} QkRateTransfer;

QkKernel *qk_rate_new(const QkSlot *slots, uint32_t nslots, const QkRateTransfer *transfers, uint32_t ntransfers);

/* The gains of the loops of stocks (ADR 0024, ADR 0025). A gain is the
 * change of a flow for one unit of a stock, in 1/s: an IN slot with the
 * dimension "s^-1". The compiler makes the gains from the laws of the
 * content.
 *
 * A loop is a set of stocks in which each stock follows each other stock,
 * through the flows of all kernels native.rate. The world stops each kernel
 * at the earliest horizon of all kernels, so one kernel can limit the steps
 * of a loop for all kernels on it: the owner of the loop. The owner gets the
 * gains of the loop and the rates of its flows. Each kernel gets the gains of
 * its own flows, to know when it must watch a flow.
 *
 * An entry is one of seven kinds:
 *
 * - QK_GAIN_LOOP: a gain of a loop of the owner. `loop` numbers the loop in
 *   this kernel, from 0. `row` and `column` number the stocks of the loop,
 *   from 0: the gain is of a flow on the stock `row`, for the stock
 *   `column`. `slot` is the gain. `minus` is true if the flow takes from the
 *   stock `row`. `transfer` is QK_NONE.
 * - QK_GAIN_RATE: a rate of a flow on a stock of the loop `loop`. The owner
 *   reads it only to see if the loop moves. `slot` is an IN slot, or a STOCK
 *   (a speed is the rate of a position). `row`, `column` and `transfer` are
 *   QK_NONE, and `minus` is false.
 * - QK_GAIN_FLOW: a gain of the flow of the transfer `transfer`, or QK_NONE
 *   in `slot` if the flow follows no stock of a loop. `loop`, `row` and
 *   `column` are QK_NONE, and `minus` is false.
 * - QK_GAIN_LEVEL: the value of the stock `row` of the loop `loop`, for the
 *   size rule. `slot` is the STOCK slot of the stock, or an IN slot with a
 *   copy of the stock with its dimension and scale. The compiler gives it
 *   for a stock that a gain of the loop follows. `column` and `transfer` are
 *   QK_NONE, and `minus` is false.
 * - QK_GAIN_NET: the net flow of all kernels on the stock `row` of the loop
 *   `loop`, or its negative, in units of the stock for each second. Each
 *   QK_GAIN_LEVEL has one QK_GAIN_NET for the same stock, and the other way.
 *   `slot` is an IN slot, or a STOCK (a speed). The other fields are as for
 *   QK_GAIN_LEVEL.
 * - QK_GAIN_TOL: a tolerance of a flow on a stock of the loop `loop`, also of
 *   a flow of another kernel. `slot` is an IN slot with no dimension, of any
 *   scale. `row`, `column` and `transfer` are QK_NONE, and `minus` is false.
 * - QK_GAIN_OWN: the transfer `transfer` of this kernel moves the stock `row`
 *   of the loop `loop`, a stock with a QK_GAIN_LEVEL entry. `minus` is true
 *   if it takes from the stock. `slot` and `column` are QK_NONE. While the
 *   net flow has no bound, as a sum that does not fit its cell, the size rule
 *   takes the flows of these transfers in place of the net flow.
 *
 * The limit of a loop. While each rate of the loop is zero, the loop gives no
 * limit, so a world at rest takes long steps. A gain with no bound counts as
 * zero, and the kernel of its flow watches that flow while the gain has no
 * bound. The step is at most half of the
 * time constant: 1 / (2 × bound), where bound is an upper limit for the
 * largest size of an eigenvalue of the matrix of the loop. That matrix has
 * the sum of the sizes of the gains of each row and column. The size of a
 * gain is the larger end of its range. For a loop of two stocks that swings,
 * the step is also at most a second limit, with T and D the trace and the
 * determinant of the signed gains. For a damped swing (T < 0) it is
 * |T| / (2 D): explicit steps of a damped swing grow above that step. With
 * very little damping that step is short, and the run is slow. For T >= 0 no
 * explicit step is stable, and the second limit is tolerance / root(D), for
 * the smallest tolerance of the entries QK_GAIN_TOL of the loop: the swing
 * then gains at most half of the tolerance in size for each radian. A loop
 * with no such entry takes the smallest tolerance of the transfers of the
 * kernel, because the owner cannot see the tolerances of other kernels then.
 * The limit holds for each step, also the first step after a jump of a
 * rate.
 *
 * The size rule. The kernel reads a gain at the start of a step, and a gain
 * can follow a stock: the gain of volume² / k is zero at an empty tank. For
 * each stock with a QK_GAIN_LEVEL entry, while the loop moves, a step moves
 * the stock by at most a half of its size, or by one quantum for an empty
 * stock: the step is at most that amount divided by the size of the net
 * flow. The rule holds also while a gain of the loop has no bound. The
 * value and the net flow have the scales of their slots, and the balance
 * below does not touch them: it is only for the gains.
 *
 * Each gain slot can have its own scale, and the gains of a loop can differ
 * by many powers of ten: the compiler puts the sizes of the stocks in them
 * (ADR 0025 section 5). At each predict the kernel reads each gain with the
 * scale of its slot, and it balances the gains of the loop by their values:
 * it takes an exponent for each stock so that the gains of each stock for
 * other stocks and of other stocks for it are of like size. That scales the
 * matrix as D^-1 M D, so the bound, the trace and the determinant do not
 * change.
 *
 * Then the kernel adds in units of 10^-18 per tick. A gain below one unit
 * counts as one unit. A gain that is above 4 per tick after the balance
 * gives the loop a step of one tick. A sum stops at 4 per tick, and the step
 * is one tick then. No path makes a gain smaller than it is. */
enum { QK_GAIN_LOOP, QK_GAIN_RATE, QK_GAIN_FLOW, QK_GAIN_LEVEL, QK_GAIN_NET, QK_GAIN_TOL, QK_GAIN_OWN };

typedef struct {
    uint32_t kind;       /* QK_GAIN_LOOP, QK_GAIN_RATE, QK_GAIN_FLOW, QK_GAIN_LEVEL, QK_GAIN_NET, QK_GAIN_TOL or QK_GAIN_OWN */
    uint32_t loop;       /* the number of the loop in this kernel, or QK_NONE */
    uint32_t row;        /* the stocks of a loop, from 0, or QK_NONE */
    uint32_t column;
    uint32_t slot;       /* the gain or the rate: a slot index, or QK_NONE */
    uint32_t transfer;   /* QK_GAIN_FLOW: the index of the transfer. Else QK_NONE */
    bool     minus;
} QkRateGain;

/* qk_rate_new_gains is qk_rate_new with the gains.
 *
 * A flow has one guard at least: the gains, or the watch for turns (ADR 0020
 * section 5). `guarded` has one entry for each transfer, or it is NULL for
 * no transfer. True says that the gains show each stock that the rate of the
 * transfer can follow, and that the owners of the loops limit the step. Such
 * a transfer has no turn count, no cap and no noise rule while each of its
 * own gains has a bound. The kernel watches each other transfer, as with
 * qk_rate_new.
 *
 * The result is NULL for an entry with no meaning: a kind that does not
 * exist, a slot that is not an IN slot (or a STOCK for a rate), a gain slot
 * with another dimension than "s^-1", a transfer that does not exist, a field
 * that is not QK_NONE where the kind has no use for it, a mark `minus` on
 * another kind than QK_GAIN_LOOP and QK_GAIN_OWN, two equal entries, numbers
 * of loops or of stocks that leave gaps, a loop with no gain, a loop with no
 * rate, a rate or a tolerance of a loop with no gain, a value or a net flow
 * of a stock that is not in its loop, or with no partner, two values or two
 * net flows of one stock, one slot for a value and its net flow, a value or
 * a net flow that is the tolerance of a transfer, a net flow whose dimension
 * is not that of its value for each second, an entry QK_GAIN_OWN for a stock
 * with no value, a transfer with an entry with no slot and an entry with a
 * slot, and a guarded transfer with no entry of its own. The kernel reads
 * the texts of the dimensions with the grammar of ADR 0009 section 10. It
 * cannot read the name of a base dimension of the world, because it is made
 * before the world: then it does not check the dimensions of that rule.
 *
 * The kernel cannot see that the list of the rates of a loop is not
 * complete. A loop gives no limit while each rate in its list is zero, so a
 * rate that is not in the list can move the loop with no limit. The caller
 * gives the rate of each flow on each stock of the loop. */
QkKernel *qk_rate_new_gains(const QkSlot *slots, uint32_t nslots, const QkRateTransfer *transfers, uint32_t ntransfers,
                            const QkRateGain *gains, uint32_t ngains, const bool *guarded);
void      qk_rate_free(QkKernel *k);

#endif
