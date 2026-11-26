---
status: proposed
---

# The gains of a stock come from the flows of all kernels, and each kernel on the stock keeps the same limit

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

This ADR gives the details. The section "What this ADR adds to the short form" lists each detail that the short form did not have. Those details wait for the decision of the project owner.

The sources of the design point the same way. The type system is the dependency system, so the compiler knows which flow follows which stock. The runtime must limit a step before it advances past an interaction, and not after it sees one. Phenomena that share a conserved quantity need a coordinated transfer mechanism. ADR 0009 section 9 says that tightly coupled physics needs one kernel or short horizons, and it calls that the main weakness of the decision. This ADR is the short horizons, from a fact that the compiler has.

## Decision

### 1. The answer rate of a stock

A stock and the flows that follow it are a loop. The answer rate of the stock says how fast that loop answers, in 1/s. Its time constant is 1 / answer rate. The answer rate of a stock is the sum of three parts:

- **Its own gains.** For each flow on the stock that follows the stock: the size of the change of the flow for one unit of the stock.
- **Its pairs.** For another stock that follows this stock and that this stock follows back: the root of (the gains of the flows on this stock for the other) × (the gains of the flows on the other stock for this one).
- **Its ring gains.** For another stock in a larger loop: the gains of the flows on this stock for the other, with the sizes of the two stocks (section 3).

A flow of any kernel `native.rate` counts, and not only the flows of one kernel.

A kernel `native.rate` keeps its step at half of the shortest time constant of the stocks that it moves, as in ADR 0024 section 3. A kernel whose rates are all zero has no limit.

The root of the product is the right number for a pair. The two gains have units that do not add: a change of a flow of mass for one joule, and a change of a flow of heat for one kilogram. Their product is in 1/s², for each unit of the two stocks. For two rooms with a wall, the root is the conductance divided by the root of the product of the two capacities.

### 2. The loops of the stocks

The compiler makes a graph of the stocks that a kernel `native.rate` moves. An edge from the stock j to the stock i says that a flow on i follows j. A loop is a set of stocks in which each one follows each other one, directly or through more stocks (a strong component of the graph).

- **A stock j outside the loop of i is an input for i.** It makes no loop, so it limits no step. The flow gets no gain for j, and the compiler makes no cell for one. The heat of a fire follows the wood, and the wood does not follow the heat of the room: the heat has no gain.
- **A loop that is a tree of pairs uses the pair rule.** One stock is such a loop. Two stocks that follow each other are one. Three rooms in a row are one. For such a loop, the largest answer rate is an upper limit for how fast the loop can answer, with no size of a stock in it. The reason is an argument, and no test can prove it. A tree of pairs has a scaling of its stocks that makes the two gains of each pair equal. The largest row sum of a scaled matrix is a limit for its eigenvalues.
- **A loop with a ring uses the ring gains.** Three tanks in a circle are a ring. The pair rule can be too small there: a ring in one direction has pairs with a product of zero. The ring gains are a limit by the same argument, with the sizes as the scaling. They can be too large by the ratio of the sizes of two stocks.

### 3. The size of a stock is a constant

The pass of ADR 0024 works in a relative form, with the size of a stock as its factor. This ADR keeps the form and changes the size. The size is a constant: the smallest power of ten of whole units that is larger than the stock at the start. It is 1 unit for an empty stock.

- The size is never zero, and a stock that changes its sign changes nothing. `quad-dhd` cannot occur.
- The size is not in an own gain or in a pair. It only keeps the scales of the inner values in range.
- The size is in a ring gain. It is the scaling of the ring.
- The pass runs after the start (ADR 0019 section 3), because it needs the start values.

### 4. A flow has one guard at least

A flow is guarded by the gains, or the kernel watches its rate for turns (ADR 0020 section 5). There is no third case.

The compiler marks a flow as watched if it cannot tell what the rate follows:

- A law of a model that is not the model of the flow is on the way (as in ADR 0024).
- A law on the way has no direction (see below).
- A kernel writes a cell on the way (an `OUT` or `STATE` slot). The compiler cannot see what the kernel does.
- The rate follows a stock that only a kernel in C moves.
- The arithmetic of a gain does not fit, or a field has the path of a gain (as in ADR 0024).
- A stock of the flow has a gain of a flow of a model of another phenomenon. That gain has a value only while the model is active, so the kernel does not get it.

A flow that follows a stock that another kernel `native.rate` moves is not watched for that reason. The loops of section 2 cover it.

**The direction of a law.** A law is a relation. The pass finds which cell each law computes: a law with one cell that is not given computes that cell. A field with a range or with no value is an input: the application or a later value gives it. So when no law has only one open cell, a cell that only one law reads is an input. The rate or the ratio of a flow is never an input. A law that still has two open cells has no direction.

**At run time.** While a gain of a stock has no bound, that stock has no limit. The kernel then watches each of its flows on that stock, until the gain has a bound again.

**When the kernel is made.** A transfer that is marked as guarded names the gains as its guard. Each stock that it moves must have an entry in the gains of the kernel, or `qk_rate_new_gains` gives NULL. An entry can say that the stock has no gain.

### 5. Each kernel on a stock gets the gains of that stock

The compiler gives each kernel `native.rate` the gains of each stock that it moves, as `IN` slots. The kernel computes the answer rate.

The world gives a kernel only the cells of its own phenomenon, and a cell of another phenomenon only through a port. So a gain of a flow of another phenomenon gets a copy. The copy is an inner value in the phenomenon of the reader, with an equation that makes it equal to the gain. A law that reads through a port has the same form.

A pump with a constant rate follows no stock. Its kernel still gets the gains of the tank that it fills, because its step moves that tank.

### 6. Kernels that share a stock stop at the same times

Each kernel on a stock has the same limit for that stock. But each kernel predicts at its own times, and steps from those times lie between each other. Three kernels with a limit of 25 s then make the world stop each 6 s.

So for a stock that a kernel shares, the limit is a grid of the time. The kernel stops at the next multiple of the largest power of two ticks that is not above the limit. Kernels on one stock then stop at the same times, also if their limits are not the same. A step on the grid is between a quarter and a half of the time constant.

A stock is shared if a flow of another kernel `native.rate` moves it, or if it has a gain of such a flow. A stock of one kernel has no grid.

### 7. The contract

- `include/quad/kernel.h` does not change, and the world does not change.
- `qk_rate_new_gains` takes a list of `QkRateGain` and a list of marks `guarded`. An entry has the slot of the stock, the slot of the gain, and a number for the pair or `QK_NONE`. It has the mark `back` for a gain of a flow on the other stock of a pair, and the mark `shared`.
- `QkRateTransfer` does not change, so content in C that uses `qk_rate_new` compiles as before. Each transfer of `qk_rate_new` is watched.
- The IR has the list for each kernel use (`QiGain`). The text of the IR has one line for each entry: `stock a.volume: the gain a.pass.gain.sink_1, back from b.volume, shared`.
- The saved state of the kernel does not change.

### 8. The long-term owner is the host

The limit of a stock is a fact of the coupling between kernels, and coupling is the business of the host. ADR 0009 section 9 reserves a mode for it: a kernel with the flag `QK_RATES` reports its rates, and the host solves a group of such kernels as one system.

This ADR is a bridge to that mode. Three of its parts are costs of the bridge, and they end with it. Each kernel on a stock computes the same number (section 5). A gain of another phenomenon needs a copy (section 5). The kernels need a grid to stop together (section 6). The general kernel contract gets no way to declare a gain. A kernel in C that needs one is a reason to build the host mode.

## What this ADR adds to the short form

The project owner agreed to three things. The compiler computes a step limit for each stock from every flow on it. Each kernel that moves the stock obeys it. The three conditions hold. Each point below is more than that.

- The pair rule with the root of the product, and no size of a stock in it (section 1).
- The loops of the stocks: a stock outside the loop gets no gain and no cell, and a loop with a ring keeps the sizes (section 2). This removes the cross gains of ADR 0024 for a stock that does not follow back.
- The size of a stock is a constant, the power of ten above the start value, and the pass runs after the start (section 3).
- The rule for an input: a cell that only one law reads is given, but not a rate or a ratio (section 4).
- A cell that a kernel writes makes a flow watched (section 4). ADR 0024 gave such a flow no gain and no watch.
- A flow that follows a stock of another kernel `native.rate` is not watched for that reason (section 4). ADR 0024 watched it.
- While a gain has no bound, the kernel watches the flows on that stock (section 4). ADR 0024 gave no limit and no watch then.
- The form of condition 2 (section 4). The check when the kernel is made sees only that a guarded transfer has an entry for each stock. It cannot see that the compiler was right about the mark.
- The copy cell and its equation for a gain of another phenomenon (section 5). The first plan was a slot on the cell of the other phenomenon. The world refuses that slot.
- A kernel with a constant rate gets the gains of the stock that it moves (section 5).
- The grid of the time for a shared stock (section 6).
- The form of the contract: a list of entries and a list of marks, and `QkRateTransfer` as it was (section 7). One list of marks parallel to the transfers stays.
- A gain of a flow of a model is not given to a kernel of another phenomenon (section 4).

## Acceptance tests

1. Five phenomena take from one tank through a port, each with `base + volume / 100 s`. The volume stays at its balance of 0.2 m^3 (`quad-c7d`).
2. A leak with `empties: >=90s & <=110s`. The flow has a gain with a range, and the volume stays at 0.198 m^3 (`quad-vdp`).
3. A tank at rest for 100000 s, with its tap in another kernel. After the tap starts, the volume after 500 s is the balance of 5 m^3, and not 500 m^3 (`quad-ysx`, the case of two kernels).
4. Two charges of -5 C and 5 C with a wire. The run does not stop, and each charge is 0.677 C after one life (`quad-dhd`).
5. A pump fills the tank a and follows the level of the tank b, and a runs into b. No flow is watched, the tanks come to 1/3 and 2/3 m^3, and the three kernels need fewer than 16000 steps for 200000 s.
6. A heater that follows the temperature of a room that only a wall in C moves is watched. Two rates in one law with no value are watched.
7. A fire in a room: the heat has no gain and no cell for one.
8. The kernel alone: a pair with the gains 0.04 and 0.01 and an own gain of 0.01 gives an answer rate of 0.03 per second. A gain with no bound gives a run that is still right.
9. A gain slot of scale 8 with a value of 9 × 10^18 does not overflow (`quad-zfr`). A chain of 100000 laws compiles (`quad-h4y`, checked by hand).
10. A guarded transfer on a stock with no entry gives NULL.
11. Each test of ADR 0024 passes, with new expected text where the rows of the IR changed.

## Measurements

Steps of the world, for the same inputs, on `flow-gain` (81e0947) and on the prototype (`stock-limit`, a318fb5). The inputs are in `tests/data/boundary/` and in the session scratch directory.

| Case | `flow-gain` | prototype |
|---|---|---|
| Five kernels on one tank (`gain/multi.quad`) | 1.14 m^3, wrong | 0.2 m^3, 753 steps |
| A leak with an input for its time (`gain/unset.quad`) | 19.2 m^3, wrong | 0.2 m^3, 147 steps |
| Two charges (`gain/charge.quad`) | the run stops | -0.670 C, 297 steps |
| A tap in another kernel after a rest (`gain/wake.quad`) | 500 m^3, wrong | 5 m^3, 436 steps |
| A basin with a large base (`rate/through.quad`) | 0.2 m^3, 156 steps | 0.2 m^3, 147 steps |
| A heater on a room with a wall | 1609 steps | 1603 steps |
| A tank and a leak in two kernels (`two-kernels.quad`) | 3570 steps | 4548 steps |
| A loop through three kernels (`control.quad`) | 9781 steps | 14583 steps |
| The plant for 10 h | 175769 steps, 6.3 s | 178795 steps, 5.9 s |
| The plant: cells and propagators | 152 and 101 | 149 and 94 |
| A leak of `volume² / k` from an empty tank (`gain/quadleak.quad`) | 500 m^3, wrong | 500 m^3, wrong |
| A leak that saturates (`gain/mm.quad`) | -2.0 m^3, wrong | -2.0 m^3, wrong |
| A pipe and a wall for 12 h (`noise/pipe.quad`) | 2.05 million steps | 2.06 million steps |

The three cases with more steps are the cost of the grid (section 6) for a shared stock: 27 % and 49 % more steps, and 2 % for the plant. Without the grid, the loop through three kernels needs 35594 steps.

## Open points

- **A gain that changes fast inside one step.** The kernel reads the gain at the start of a step. For `volume² / k` the gain is zero at an empty tank, and for a leak that saturates it grows by 10^6 near the empty tank. The limit from the start of the step is far too long then. Two inputs of the hunt still give wrong results. The study names a candidate: a slope predicted from the gain times the net flow of the stock, and a floor on the allowed change of a rate.
- **Very short steps near a rate of zero** (`quad-a43`). This ADR does not change the tolerance rule.
- **A kernel in C on a stock.** Its flows add no gain to the stock, because the compiler cannot see its law. A flow that follows such a stock is watched. A flow of `native.rate` on a stock that a wall also moves has the limit of its own gains only.
- **A loop with a ring.** The ring gains can give a step that is too short by the ratio of two sizes. No case of the two hunts has a ring, so no measurement shows the cost.
- **Content that swings by its laws.** A mass on a spring gains size slowly with explicit steps, for each step length. This ADR does not change that.
- **Cost.** A kernel with a constant rate on a shared stock gets a copy of each gain of that stock. A chain of 100000 laws compiles in 13 s, and a chain of 50000 in 3.6 s: the time grows with the square of the length. A chain of 20000 laws needs the same 0.6 s on `flow-gain`, so this cost is older than the pass of this ADR. Its cause is not measured.
- **The margin.** A step on the grid is a quarter to a half of the time constant. A grid at up to one time constant has fewer steps and a smaller margin for a loop that swings.

## Considered options

- **ADR 0024 with small repairs.** A watch for a stock that another kernel moves, and the absolute value for the size. It keeps the kernel as the unit, so each new defect of the same family needs its own repair. The loop through two kernels stays with the watch and its defects (`quad-txi`, `quad-lop`).
- **One cell with the limit for each stock.** The compiler adds the gains with propagators, and each kernel reads one cell. The IR has no absolute value and no root, and both would be new propagators of the world. We rejected it for the bridge.
- **The host reads the limit.** The world gets a cell that limits its step. No kernel can ignore it, and no grid is necessary. But the world then has a second way to a horizon next to `predict`, and the planned way for the host is the group mode of ADR 0009 section 9. We rejected it for the bridge, and it is the direction of section 8.
- **A slot on the gain cell of the other phenomenon.** The world refuses it, because a kernel reads another phenomenon only through a port (ADR 0006, ADR 0009). We kept that rule and made the copy.
- **The sizes of the stocks for each loop** (ADR 0024). A proven limit for each loop, but a stock that does not follow back gets a limit also, and the limit of a pair depends on the sizes. We kept it only for a ring.
- **No grid.** Fewer steps for two kernels, and many more for three (35594 against 14583).

## Consequences

- A stock that many kernels move has one limit, and each of those kernels has it. A loop through kernels of `native.rate` is not watched, so it has no turn count, no cap and no noise rule.
- A flow that follows a field with a range or an input has a gain.
- A stock can be negative, zero or of any size at the start.
- A flow that follows only a stock that does not follow back has no gain and no cells for one. The plant has 3 cells and 7 propagators fewer than with ADR 0024.
- Two kernels on one stock need up to two times the steps of one kernel with the same flows, because of the grid.
- The text of the IR has new lines for the gains of each stock.
- The rate kernel still has two step rules, and the compiler selects one for each flow. A wrong mark gives a wrong result with no error. Section 4 makes the mark safe where the compiler knows that it does not know.
- ADR 0024 sections 2, 3 and 5 change: the unit is the stock, the size is a constant, and "a loop through two kernels" is no reason to watch. If the project owner accepts this ADR, ADR 0024 gets a note that points here.
