---
status: proposed
---

# The gains of a stock come from the flows of all kernels, and one kernel owns the limit of each loop of stocks

## The problem

ADR 0024 (proposed) gives the rate kernel a fact that it did not have: how strongly a rate follows a stock. The compiler makes that fact from the laws, as a cell with the name gain. The kernel keeps its step at half of the time constant, which is 1 / gain.

ADR 0024 makes the gains for each kernel. An independent hunt on its branch (`flow-gain`, 81e0947) found that this unit is wrong. A stock belongs to all its flows, and each defect was a fact of the stock that one kernel computed alone:

| Ticket | Defect |
|---|---|
| `quad-c7d` | Five kernels take from one tank. Each kernel limits its step by its own gain, and the tank has five times that gain. The volume diverges. |
| `quad-vdp` | A law has a field with a range or with no value. The pass finds no direction for the law, so the flow has no gain and no watch. The volume diverges. |
| `quad-dhd` | The pass divides by the stock and one unit. A stock at minus one unit stops the run. |
| `quad-ysx` | A tap is in another kernel than the leak. The kernel of the tap has no gain, and its first step after a long rest is far too long. |
| `quad-h4y` | The pass calls itself for each law of a chain. A chain of 100000 laws uses all of the stack. |
| `quad-zfr` | A gain slot with a large scale overflows the arithmetic of the kernel. |

The project owner chose the direction on 2026-11-26, after a study of the prior art (`reports/Step control for stock flow kernels.md`, not committed). The compiler computes a step limit for each stock, from every flow on that stock. Each kernel that moves the stock obeys it. The owner gave three conditions:

1. The general kernel interface does not change.
2. A flow with no limit and no watched mark is an error when the kernel is made.
3. This ADR names the host group mode of ADR 0009 section 9 as the long-term owner of this duty.

The first prototype (a318fb5) gave each kernel on a stock all gains of that stock. A second hunt found that this form fails also, and the owner said on the same day to repair what the hunt found:

| Ticket | Defect of the first prototype |
|---|---|
| `quad-d2t` | 100 kernels on one stock make 31201 cells, against 1701 before. Each kernel had its own copy of each gain. |
| `quad-mmd` | A ring of three tanks with different start sizes needs up to one step for each tick. The limit of a ring had the sizes of the stocks in it. |
| `quad-jy0` | A damped loop that swings never comes to rest. The limit did not know that the loop swings. |
| `quad-z4e` | A gain law divides by a cell that is zero, and the run stops on valid content. |
| `quad-phs` | A rate that only inequalities bound has no gain and no watch. |

This ADR describes the form after those repairs. The section "What this ADR adds to the short form" lists each detail that the short form did not have. Those details wait for the decision of the project owner.

The sources of the design point the same way. The type system is the dependency system, so the compiler knows which flow follows which stock. The runtime must limit a step before it advances past an interaction, and not after it sees one. Phenomena that share a conserved quantity need a coordinated transfer mechanism. ADR 0009 section 9 says that tightly coupled physics needs one kernel or short horizons, and it calls that the main weakness of the decision. This ADR is the short horizons, from a fact that the compiler has.

## Decision

### 1. The loops of the stocks

The compiler makes a graph of the stocks that a kernel `native.rate` moves. An edge from the stock j to the stock i says that a flow on i follows j. A loop is a set of stocks in which each one follows each other one, directly or through more stocks (a strong component of the graph). One stock that a flow on it follows is a loop also.

A stock j outside the loop of i is an input for i. It makes no loop, so it limits no step. The flow gets no gain for j, and the compiler makes no cell for one. The heat of a fire follows the wood, and the wood does not follow the heat of the room: the heat has no gain.

A flow of any kernel `native.rate` counts, and not only the flows of one kernel.

### 2. The limit of a loop

The gains of a loop are a matrix: one row and one column for each stock, and in each place the gains of the flows on the row stock for the column stock. The step is at most half of the time constant of the loop: 1 / (2 × bound). The bound is an upper limit for the largest size of an eigenvalue of that matrix.

- **The bound does not depend on the sizes of the stocks.** The kernel computes it with a known method for a matrix with no negative parts (the Collatz–Wielandt bound). For each list x of positive numbers, the largest of (M x) / x over the rows is an upper limit. The kernel starts with the largest row sum and makes x better with a power iteration, for at most 64 rounds. Each round gives a valid limit, and the kernel keeps the smallest.
- **A loop of two stocks that swings has a second limit.** The kernel has the four sums of the gains with their signs. With T their trace and D their determinant, the loop swings if T² < 4 D. Explicit steps of a damped swing grow above the step |T| / D, so the step is also at most |T| / (2 D). For this limit the kernel computes the trace again from the gains on the diagonal, in units of 10^-36 for each tick, and it rounds each of them toward zero. The sign of the trace is the sign of the exact sum. A damped swing with a trace below one such unit gets a step of one tick. Before, a trace of a few units of the sums made the limit too long by a factor of up to 10^8 (`quad-14k`).
- **A swing with no damping has a floor in place of the second limit.** With a trace of zero or above, no step is stable. The step is then at most tolerance / root(D), so explicit steps add at most half of the tolerance to the size of the swing for each radian. The tolerance is the smallest tolerance of the flows on the loop: the compiler gives the owner the tolerance of each of them (`quad-x50`). A damped swing has no floor: its second limit goes to zero with its damping, and its result is right. The project owner chose this on 2026-11-26 (`quad-k77`, `quad-tkx`), in place of a floor for each swing, which made a damped swing grow.
- **A loop at rest gives no limit.** While each rate of each flow on the loop is zero, nothing moves, and a long step is exact.
- **A gain with no bound counts as zero.** The other gains of the loop still limit the step, and section 4 says what guards the flow of that gain.

The limit holds for each step, also the first step and the step after a jump of a rate.

### 3. One kernel owns the limit of a loop

The world stops each kernel at the earliest horizon of all kernels, and advances each kernel to it. So one kernel can report the limit of a loop, and the other kernels on the loop obey it through the world.

- **The owner** of a loop is the kernel `native.rate` with the lowest index that moves a stock of the loop and that is not a kernel of a model.
- **A kernel of a model** that moves a stock of the loop is an owner also. It runs only while its model is active, and its gains have values only then.
- The compiler gives an owner each gain of the loop that it can read, and the rate of each flow on the loop. The owner reads the rates only to see if the loop moves.
- The world gives a kernel only the cells of its own phenomenon, and a cell of another phenomenon only through a port. So a gain or a rate of another phenomenon gets a copy in the phenomenon of the owner: an inner value and an equation. A law that reads through a port has the same form. Only an owner gets copies.
- Each kernel, owner or not, gets the gains of its own flows. It needs them for section 4.

### 4. A flow has one guard at least

A flow is guarded by the gains, or the kernel watches its rate for turns (ADR 0020 section 5). There is no third case.

The compiler marks a flow as watched if it cannot tell what the rate follows:

- A law of a model that is not the model of the flow is on the way (as in ADR 0024).
- A law on the way has no direction (see below).
- A kernel writes a cell on the way (an `OUT` or `STATE` slot). The compiler cannot see what the kernel does.
- An inequality or a condition bounds a cell on the way against a cell that is not a constant of the content.
- The rate follows a stock that only a kernel in C moves.
- The arithmetic of a gain does not fit, or a field has the path of a gain (as in ADR 0024).
- A loop of the flow has a gain of a flow of a model of another phenomenon. That gain has a value only while the model is active, so the owner does not get it.

A flow that follows a stock that another kernel `native.rate` moves is not watched for that reason. The loops cover it.

**The direction of a law.** A law is a relation. The pass finds which cell each law computes: a law with one cell that is not given computes that cell. A field with a range or with no value is an input: the application or a later value gives it. So when no law has only one open cell, a cell that only one law reads is an input. The rate or the ratio of a flow is never an input. A law that still has two open cells has no direction.

**At run time.** While a gain of a flow has no bound, the kernel of that flow watches the flow, until the gain has a bound again.

**When the kernel is made.** A transfer that is marked as guarded names the gains as its guard. It must have an entry of its own in the gains of the kernel, or `qk_rate_new_gains` gives NULL. An entry can say that the flow follows no stock of a loop.

### 5. A gain computes in one direction, and it has a constant size of the stock

- **One direction.** A propagator of the network is a relation in each direction. A relation of a gain can narrow a cell of the content, and it cannot hold if it divides a number that is not zero by a cell that is zero. So each propagator that the gain pass makes computes its result from its inputs only. A quotient by a range with zero in it gives a result with no bound. The network has one new function for this (`qn_compute`), and a propagator of the IR has the mark `one way`.
- **The size of a stock.** The pass of ADR 0024 works in a relative form, with the size of a stock as its factor. This ADR keeps the form and changes the size. The size is a constant: the smallest power of ten of whole units that is larger than the stock at the start. It is 1 unit for an empty stock. It is never zero, and a stock that changes its sign changes nothing. The size only keeps the scales of the inner values in range: the limit of section 2 does not depend on it.
- **The scale of a gain.** A gain of a flow on the stock i for the stock j has the ratio of the two sizes in it. With an ocean and a pond in one loop that ratio is 10^12, and the gain does not fit a cell with 12 decimals (`quad-b26`). A rule for the scale from the sizes alone fits one family of laws and not another (`quad-qfe`). So the compiler takes the scale of each gain cell from the value of the gain at the start, with 9 digits in the cell. A gain that is zero or has no bound at the start gets 12 decimals plus the difference of the exponents of the two sizes.
- **The kernel balances the gains.** The gains of one loop can differ by 30 decimals and more. At each prediction the kernel reads each gain with its own scale, and it gives each stock an exponent so that the gains to and from the stock have like sizes. Only then it adds. The bound, the trace and the determinant do not depend on these exponents. A gain that is still above the range of the arithmetic gives the loop a step of one tick. The kernel never makes a gain smaller (`quad-sab`). The balance repeats its rounds until no exponent changes, with at most 2 n + 8 rounds for a loop of n stocks. A fixed count of 8 rounds was not enough for a chain of 12 stocks, and the chain got a step of one tick (`quad-14k`).
- The pass runs after the start (ADR 0019 section 3), because it needs the start values. A gain cannot contradict, so the check of the start does not need the gains.

### 6. The contract

- `include/quad/kernel.h` does not change. The behavior of the world does not change. `src/world.c` has an index for the assumptions of a kernel, so that an owner with thousands of slots is not slow (`quad-zl8`).
- `include/quad/network.h` gets `qn_compute`.
- `qk_rate_new_gains` takes a list of `QkRateGain` and a list of marks `guarded`. An entry is a gain of a loop, a rate of a loop, or a gain of a transfer of the kernel. A gain of a loop has the numbers of its loop, row and column, and the mark `minus` for a flow that takes from the row stock.
- The constructor gives NULL for an entry with no meaning. `include/quad/kernels.h` lists the cases.
- `QkRateTransfer` does not change, so content in C that uses `qk_rate_new` compiles as before. Each transfer of `qk_rate_new` is watched.
- The IR has the list for each kernel use (`QiGain`). The text of the IR has one line for each entry: `loop 0: row a.volume, column b.volume, the gain a.pass.gain.source.4`, `loop 0: the rate b.outflow`, `transfer leak: its gain b.leak.gain.source`.
- The saved state of the kernel does not change.

### 7. The long-term owner is the host

The limit of a loop is a fact of the coupling between kernels, and coupling is the business of the host. ADR 0009 section 9 reserves a mode for it: a kernel with the flag `QK_RATES` reports its rates, and the host solves a group of such kernels as one system.

This ADR is a bridge to that mode, and its unit is the same: a group of stocks that follow each other. Two of its parts are costs of the bridge, and they end with it. A kernel computes the limit of a loop that other kernels move also (section 3). A gain or a rate of another phenomenon needs a copy (section 3). The general kernel contract gets no way to declare a gain. A kernel in C that needs one is a reason to build the host mode.

## What this ADR adds to the short form

The project owner agreed to three things. The compiler computes a step limit for each stock from every flow on it. Each kernel that moves the stock obeys it. The three conditions hold. The owner also said to repair the findings of the second hunt. Each point below is more than that.

- The unit is a loop of stocks, and not one stock. A stock outside the loop gets no gain and no cell (section 1). This removes the cross gains of ADR 0024 for a stock that does not follow back.
- The limit is a bound for the largest eigenvalue, by an iteration with at most 64 rounds (section 2).
- The second limit for a loop of two stocks that swings, and the floor for a swing with no damping (section 2). The floor and its limit to such swings are decisions of the project owner.
- The owner gets the tolerance of each flow on its loop (section 2).
- A gain with no bound counts as zero, and the other gains of its loop still limit the step (section 2).
- The scale of a gain cell comes from the value of the gain at the start, and the kernel balances the gains of a loop by their values at each prediction (section 5).
- The count of the rounds of the balance, 2 n + 8, and the trace in units of 10^-36 for each tick for the second limit (sections 2 and 5).
- The index for the assumptions in the world (section 6).
- One kernel owns the limit of a loop, and the other kernels obey it through the step of the world (section 3). The short form says that each kernel obeys the limit. It does not say that one kernel computes it.
- The rule for the owner, and that each kernel of a model is an owner (section 3).
- The copy cell and its equation for a gain or a rate of another phenomenon (section 3). The first plan was a slot on the cell of the other phenomenon. The world refuses that slot.
- The owner reads the rates of the flows of other kernels on its loop, to see if the loop moves (section 3).
- The rule for an input: a cell that only one law reads is an input, but not a rate or a ratio (section 4).
- A cell that a kernel writes, and a cell that an inequality or a condition bounds, make a flow watched (section 4). ADR 0024 gave such a flow no gain and no watch.
- A flow that follows a stock of another kernel `native.rate` is not watched for that reason (section 4). ADR 0024 watched it.
- While a gain has no bound, the kernel watches the flow (section 4). ADR 0024 gave no limit and no watch then.
- The form of condition 2 (section 4). The check when the kernel is made sees only that a guarded transfer has an entry. It cannot see that the compiler was right about the mark.
- A gain computes in one direction, with a new function of the network and a mark in the IR (section 5).
- The size of a stock is a constant, the power of ten above the start value, and the pass runs after the start (section 5).
- The form of the contract (section 6). One list of marks parallel to the transfers stays.
- A gain of a flow of a model is not given to an owner of another phenomenon (section 4).

## Acceptance tests

1. Five phenomena take from one tank through a port, each with `base + volume / 100 s`. The volume stays at its balance of 0.2 m^3 (`quad-c7d`).
2. A leak with `empties: >=90s & <=110s`. The flow has a gain with a range, and the volume stays at 0.198 m^3 (`quad-vdp`).
3. A tank at rest for 100000 s, with its tap in another kernel. After the tap starts, the volume after 500 s is the balance of 5 m^3, and not 500 m^3 (`quad-ysx`, the case of two kernels).
4. Two charges of -5 C and 5 C with a wire. The run does not stop, and each charge is 0.677 C after one life (`quad-dhd`).
5. A pump fills the tank a and follows the level of the tank b, and a runs into b. No flow is watched, the tanks come to 1/3 and 2/3 m^3, and the world needs fewer than 10500 steps for 200000 s.
6. A ring of three tanks with one full tank of 300, 30000 and 3 × 10^6 m^3: each tank ends at one third, with at most 3000 steps for 100 s (`quad-mmd`).
7. One lake, 100 tanks and 100 pipes: at most 4000 cells (`quad-d2t`).
8. A damped swing of two stocks (x' = -5x - 30y, y' = 30x - 5y) is at rest after 50 s (`quad-jy0`).
9. An empty mixing tank with `strength == salt / water` runs, and a field with a range keeps its range (`quad-z4e`).
10. A rate between two inequalities is watched, and its stock stays at the balance. A rate bounded against a constant is not watched (`quad-phs`).
11. A heater that follows the temperature of a room that only a wall in C moves is watched. Two rates in one law with no value are watched.
12. A fire in a room: the heat has no gain and no cell for one.
13. The kernel alone: loops of one, two and three stocks with known gains give the expected counts of steps. A loop at rest gives no limit. A gain with no bound gives a run that is still right.
14. A gain slot of scale 8 with a value of 9 × 10^18 does not overflow (`quad-zfr`). A chain of 100000 laws compiles (`quad-h4y`, checked by hand).
15. The constructor gives NULL for each entry with no meaning, and for a guarded transfer with no entry.
16. A kernel of a model is an owner, also after a switch during the run.
17. Each test of ADR 0024 passes, with new expected text where the IR changed.
18. A tank of 10^12 m^3 and a tank of 1 m^3 with a pipe, and a drain in another kernel: the small tank is within 0.1 % of the exact values (`quad-b26`). The same with ratios of 10^15 and 10^18.
19. A swing with no damping takes steps of tolerance / root(D), with the smallest tolerance of the loop. A damped swing with a damping ratio below the tolerance decays to within 6 % of the exact values (`quad-k77`, `quad-x50`, `quad-tkx`).
20. A loop with no rate gives NULL (`quad-2pl`).
21. A chain of 10 stocks and a chain of 12 stocks, with gains of 10^9 and 10^-9 per second between each pair, need at most 1500 steps for 5 s (`quad-14k`).
22. A damped swing with a trace of 2.5 units of the sums gets the step of its exact trace (`quad-14k`).

## Measurements

Steps of the world, for the same inputs, on `flow-gain` (81e0947), on the first prototype (a318fb5), and on the branch `stock-limit` after the repairs. The inputs are in `tests/data/boundary/` and in the session scratch directory.

| Case | `flow-gain` | first prototype | `stock-limit` |
|---|---|---|---|
| Five kernels on one tank (`gain/multi.quad`) | 1.14 m^3, wrong | 0.2 m^3, 753 steps | 0.2 m^3, 636 steps |
| A leak with an input for its time (`gain/unset.quad`) | 19.2 m^3, wrong | 0.2 m^3, 147 steps | 0.2 m^3, 147 steps |
| Two charges (`gain/charge.quad`) | the run stops | -0.670 C | -0.670 C, 297 steps |
| A tap in another kernel after a rest (`gain/wake.quad`) | 500 m^3, wrong | 5 m^3, 436 steps | 5 m^3, 283 steps |
| A basin with a large base (`rate/through.quad`) | 156 steps | 147 steps | 147 steps |
| A tank and a leak in two kernels | 3570 steps | 4548 steps | 3566 steps |
| A loop through three kernels | 9781 steps | 14583 steps | 9712 steps |
| The plant for 10 h | 175769 steps, 6.3 s | 178795 steps, 5.9 s | 175532 steps, 3.3 s |
| A ring of three tanks, one with 30000 m^3 (`stock/tri30000.quad`) | 2105 steps | 2458658 steps | 2095 steps |
| 100 kernels on one lake (`stock/many-100.quad`) | 1701 cells, 1.2 s | 31201 cells, 29.9 s | 1996 cells, 0.5 s |
| A damped swing (`stock/o-osc-a5-b30-base.quad`) | 0, right | swings at 0.11 | 0, right |
| A level control with two ponds (`stock/cascade2.quad`) | 985 to 1015, wrong | 996 to 1004, wrong | 999.999 to 1000.003 |
| An empty mixing tank (`stock/salt.quad`) | compile error | the run stops | runs, water 0.2 m^3 |
| A rate between two inequalities (`stock/q2.quad`) | swings | swings | 0.0005 m^3 |
| A leak of `volume² / k` from an empty tank (`gain/quadleak.quad`) | 500 m^3, wrong | 500 m^3, wrong | 10 m^3, with the size rule of ADR 0026 |
| A leak that saturates (`gain/mm.quad`) | -2.0 m^3, wrong | -2.0 m^3, wrong | 0 m^3, with the size rule of ADR 0026 |
| A pipe and a wall for 12 h (`noise/pipe.quad`) | 2.05 million steps | 2.06 million steps | 2.06 million steps |
| A pond next to an ocean, with a drain (`hunt3/nog-leak.quad`) | exact | not measured | exact (swings by 10 % before the repair of `quad-b26`) |
| A ring of 1000 tanks, 10 s (`hunt3/ring1000.quad`) | 13.5 s | not measured | 6.5 s (19.9 s before the repair of `quad-zl8`) |
| A swing with a damping of 10^-5 per second, 10 s (`hunt3/osc2-1e-5.quad`) | 362 steps, wrong by 130 % | not measured | right, 1111115 steps |
| A chain of 12 stocks, 5 s (`hunt6/chain12-9t.quad`) | not measured | not measured | 1484 steps (5 million steps before the repair of `quad-14k`) |

The plant is faster because a gain that computes in one direction does not wake the network in the other directions.

## Open points

- **A gain that changes fast inside one step** (`quad-lp5`). The kernel reads the gain at the start of a step. For `volume² / k` the gain is zero at an empty tank, and for a leak that saturates it grows by 10^6 near the empty tank. The limit of this ADR does not see that change. The size rule of ADR 0026 (proposed) repairs the two inputs of the hunts.
- **Very short steps near a rate of zero** (`quad-a43`). This ADR does not change the tolerance rule.
- **A loop of three or more stocks that swings.** The second limit is only for a loop of two stocks. A lightly damped ring can still swing with steps that are too long.
- **The factor one half of the second limit.** At the step |T| / (2 D), explicit steps damp a swing at half of its true rate. One input of the hunt (`thr-osc-a0.5-b3.quad`) is at 2.6 × 10^-6 after 50 s, where the exact value is 10^-11.
- **A swing with little damping is slow.** Its second limit goes to zero with its damping. A swing with a damping of 10^-5 per second needs 1.1 million steps for 10 s (`hunt3/osc2-1e-5.quad`). The result is right.
- **A swing with no damping gains size.** The floor allows half of the tolerance for each radian: a size of 1.65 after 100 radians at a tolerance of 1 % (`hunt4/t0-0_-1_1_0.quad`). Without the floor it was 55.
- **A loop with a gain with no bound.** The flow of that gain is watched, and the other flows of the loop have the limit of the other gains only. That limit can be too long.
- **Content in C.** The kernel cannot see that the list of the rates of a loop is not complete. A loop then can be at rest for the kernel while a flow moves it.
- **A kernel in C on a stock.** Its flows add no gain to a loop, because the compiler cannot see its law. A flow that follows such a stock is watched. A flow of `native.rate` on a stock that a wall also moves has the limit of the gains of `native.rate` only.
- **More flows are watched.** A rate with a band of two conditions, and a rate bounded against a field with no value, are watched. That is safe, and it can cost steps. The watch has known defects of its own (`quad-txi`, `quad-lop`).
- **A gain that is zero at a start with a division by zero.** In the mixing tank, one gain is zero and not without a bound at the start. Another row limits the step there. A content with no other limit could take a first step that is too long.
- **Content that swings by its laws.** A mass on a spring gains size slowly with explicit steps, for each step length. This ADR does not change that.
- **Compile time.** A chain of 100000 laws compiles in 6 s to 13 s, and the time grows with the square of the length. A chain of 20000 laws needs the same 0.6 s on `flow-gain`, so this cost is older than the pass of this ADR. Its cause is not measured.
- **Each hunt found defects in the repairs of the hunt before it.** Six independent hunts ran. The loops, the owner of a loop, the gains in one direction and the bound held in each of them. The arithmetic of the gains in fixed point did not: the scale of a gain, the balance, the count of its rounds, and the rounding of the trace each needed a repair. No hunt was on the repairs of `quad-14k` yet.
- **One case of the balance is too long by 11 %.** A program of the sixth hunt with random loops of two stocks finds one damped loop whose step is 11 % above the exact limit. It is older than the repair of `quad-14k`, and its cause is not found.

## Considered options

- **ADR 0024 with small repairs.** A watch for a stock that another kernel moves, and the absolute value for the size. It keeps the kernel as the unit, so each new defect of the same family needs its own repair. The loop through two kernels stays with the watch and its defects (`quad-txi`, `quad-lop`).
- **Each kernel on a stock gets the gains of that stock** (the first prototype). Each kernel computes the same limit from its own copies. The hunt showed the cost. The cells grow with the square of the count of kernels. Kernels that predict at different times need a time grid to stop together, and the grid cost 27 % to 49 % more steps. We replaced it with one owner for each loop.
- **Roots of products for pairs, and the sizes of the stocks for a ring** (the first prototype). A ring with different sizes got a limit that was too short by the ratio of the sizes. The bound of section 2 needs no case for pairs and rings.
- **One cell with the limit for each loop.** The compiler does the arithmetic with propagators, and a kernel reads one cell. The network has no root, no largest value and no iteration. We rejected it for the bridge.
- **The host reads the limit.** The world gets a cell that limits its step. No kernel can ignore it. But the world then has a second way to a horizon next to `predict`, and the planned way for the host is the group mode of ADR 0009 section 9. We rejected it for the bridge, and it is the direction of section 7.
- **A slot on the gain cell of the other phenomenon.** The world refuses it, because a kernel reads another phenomenon only through a port (ADR 0006, ADR 0009). We kept that rule and made the copy.
- **A gain as a relation, with a check of its values at the start.** The run still stops when a divisor becomes zero later. We made the gain compute in one direction.

## Consequences

- A loop of stocks that many kernels move has one limit, and the world gives it to each kernel. A loop through kernels of `native.rate` is not watched, so it has no turn count, no cap and no noise rule.
- The cells of the gains grow with the count of the flows, and not with its square.
- A flow that follows a field with a range or an input has a gain.
- A stock can be negative, zero or of any size at the start. A gain cannot stop a run.
- A flow that follows only a stock that does not follow back has no gain and no cells for one.
- The text of the IR has new lines for the loops, and a gain propagator has the mark `one way`.
- The rate kernel still has two step rules, and the compiler selects one for each flow. A wrong mark gives a wrong result with no error. Section 4 makes the mark safe where the compiler knows that it does not know.
- ADR 0024 sections 2, 3 and 5 change: the unit is the loop, the size is a constant, and "a loop through two kernels" is no reason to watch. If the project owner accepts this ADR, ADR 0024 gets a note that points here.
