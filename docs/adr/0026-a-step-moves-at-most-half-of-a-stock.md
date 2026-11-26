---
status: proposed
---

# A step moves at most half of a stock whose gain follows the stock

## The problem

The rate kernel reads each rate and each gain at the start of a step (ADR 0020 section 4, ADR 0025 section 2). The limit of ADR 0025 is right while the gain stays about the same inside the step. Two inputs of the hunts have a gain that changes fast inside one step, and both give wrong results (`quad-lp5`, and the second case of `quad-ysx`):

| Input | Law | Result | Exact |
|---|---|---|---|
| `gain/mm.quad` | `outflow == most * volume / (volume + half)` | -2.0 m^3 after 300 s | falls to 0, never negative |
| `gain/quadleak.quad` | `outflow == volume * volume / k`, from an empty tank | 500 m^3 after 500 s | 10 m^3 |

In the first input the gain is 10^-5 per second at 1 m^3 and 10 per second at 0 m^3. The rate is almost constant while the volume is large, so the step doubles, and one step goes from 0.3 m^3 past zero. In the second input the gain is zero at the empty tank, so the loop gives no limit for the first step after a jump of the inflow.

The defect is older than the gains. The kernel before them does the same.

The project owner said on 2026-11-26 to work the tickets of the hunts. This ADR is the repair of `quad-lp5`. Each part of it is a detail that the owner did not decide. One part changes a rule of ADR 0009, and the owner decided it on the same day (section 4).

## Decision

### 1. The size rule

For a stock with the mark of section 2, one step moves the stock by at most half of its size. The size is the size of the value of the stock now. The floor is one quantum of the stock, and a step is one tick at least.

- A drain cannot pass zero in one step, and a stock comes to zero in steps that halve it.
- An empty stock fills from one quantum, and each step can add half of what is there.
- A stock that crosses zero by its laws, as a charge does, does not stall: the floor lets it pass.

The reason for one half: the limit of ADR 0025 keeps a step at half of a time constant, and explicit steps become unstable at two time constants. So a gain can grow by 4 inside a step. A stock that falls by half makes a gain of the form 1 / V² larger by 4.

The rule holds only while the loop of the stock moves (ADR 0025 section 2).

### 2. The compiler marks a stock whose gain follows the stock

A gain is a cell that the laws compute. The compiler walks back from each gain of a loop to the cells that it follows. If the walk comes to a stock of the same loop, that stock gets the mark.

- The gain of `volume / empties` is `1 / empties`. It follows no stock, so a linear tank has no mark, no rule and no cost.
- The gain of `most * volume / (volume + half)` follows the volume, so the tank has the mark.
- A gain that follows a stock outside its loop gives no mark. That stock is an input, and it does not change by the flows of the loop.

### 3. The owner of the loop keeps the rule, with the net flow of all kernels

A stock moves by all its flows. The compiler gives the owner of the loop (ADR 0025 section 3) two cells for each marked stock:

- **the value** of the stock;
- **the net flow** on the stock: the sum of the flows of all kernels `native.rate` on it, each rate times its ratio, with the flows out of the stock as negative.

The owner computes the step: half of the size of the value, divided by the size of the net flow. The world stops each kernel at the earliest horizon, so the rule holds for each kernel on the stock. A flow of another kernel that cancels a flow of the owner is in the net flow, so a tank at a balance has no limit from this rule.

Each propagator of the net flow and each copy computes in one direction (ADR 0025 section 5). One flow with no ratio in the phenomenon of the owner is its own net flow, with no new cell.

### 4. The kernel reads the value of a linked stock through a copy

ADR 0009 section 2 says that a kernel can transfer from or to a linked stock, and that it cannot read it. The owner of a loop needs the value of each marked stock of the loop, also of a stock of another phenomenon. So the compiler makes a copy: an inner value in the phenomenon of the owner, with an equation in one direction, as for a gain of another phenomenon. The kernel reads the copy as an `IN` slot.

The world does not change, and the kernel does not read a `LINK` slot. But the kernel now sees the value of a stock of another phenomenon. A law of the same phenomenon can read that value through the port already (`.tank.volume / .empties`), so the phenomenon learns nothing new. The kernel does.

The project owner allowed the copy on 2026-11-26. Without the copy, a marked stock behind a port has no rule, and the first input through a port gives -2.0 m^3 again.

So the rule of ADR 0009 section 2 becomes: a kernel cannot read a linked stock through its slot. The compiler can give a kernel a copy of the value of a linked stock, as an `IN` slot, where a rule of the kernel needs it. When the project owner accepts this ADR, ADR 0009 section 2 gets a note that points here.

### 5. What a hunt on the rule changed

An independent hunt on the first form of this rule found five defects. The repairs are part of this ADR.

- **A flow of a model of another phenomenon** (`quad-kux`). The net flow has such a flow through a copy that follows the active model: it is the flow while that model is active, and zero for each other model. Before, the owner lost the rule when such a kernel moved the stock.
- **A net flow whose range has zero in it gives no limit** (`quad-nlg`). Near zero the rate of a drain is a range from the rounding of an inner value. The stock is then at its balance within that rounding. Without this, a stock with 16 or more decimals took one step for each tick with no end.
- **A change of a rate inside its own range around zero is no change** for the tolerance rule (`quad-nlg`). The middle of such a range turns its sign at each step, and that looked like a change of 100 %.
- **The scale of the net flow** comes from the values of its terms at the start, with 9 digits, as for a gain (`quad-4tl`). Each term gets a copy with that scale before the sum. While the net flow still has no bound, the owner uses its own flows on the stock: no bound never means no rule.
- **A flow of a reaction is its rate times its ratio** (`quad-hqx`). The tolerance rule, the turns and the rest of a loop now use that product. Before, they used the rate of the reaction alone, and a reaction whose ratio follows a stock was wrong by 21 % to 24 % and never came to rest. This defect is older than the size rule.

### 6. The contract

- `QkRateGain` gets three kinds of entry: the value of a stock of a loop, the net flow on it, and a transfer of the owner on the stock (for a net flow with no bound). No field is new.
- `qk_rate_new_gains` gives NULL for a value with no net flow, for a net flow with no value, for two of one kind for one stock, and for a stock that is not in its loop. It gives NULL also if the two are one slot, if one of them is a tolerance, or if the net flow does not have the dimension of the value for each second.
- The IR has the two kinds, with the lines `loop 0: the value of tank.volume, X` and `loop 0: the net flow on tank.volume, Y`.
- `include/quad/kernel.h`, `src/world.c` and the saved state of the kernel do not change.

## What this ADR adds to the short form

The short form is "work the ticket". Each point is an added detail:

- The rule itself, and the number one half (section 1).
- The floor of one quantum (section 1).
- The mark, and that a linear law has no rule (section 2).
- The owner keeps the rule for all kernels (section 3).
- The net flow of all kernels as cells (section 3).
- The copy of the value of a linked stock (section 4). This changes what ADR 0009 section 2 allows. The project owner allowed it. The other points are not decided.
- Each repair of section 5. The rule for a flow of a reaction changes the tolerance rule of ADR 0020 section 5 for each reaction.
- Three kinds of entry in the contract of the rate kernel (section 6).

## Acceptance tests

1. A leak that saturates, from 1 m^3: the volume is never negative, for stops of 7 s to 300 s, alone and through a port.
2. A leak of `volume² / k` from an empty tank after a rest: 10 m^3 after 500 s, with one kernel and with the tap in another kernel.
3. A charge that crosses zero with a flow of `q² / k`: the same end value as with no rule. Measured: 3727 steps against 3688.
4. A stock of whole pieces with `p² / k`: the same result and steps.
5. A tap and a drain that cancel in two kernels: the stock stays at its balance, and the rule does not bind there.
6. A linear tank and a tank with a valve have no mark.
7. The kernel alone: the entries, a drain through zero, a larger net flow, and each case of NULL.
8. Each propagator that the rule adds has the mark `one way`.

## Measurements

Branch `size-rule-3` (5e2e375) against `stock-limit` (92b9d7f), same inputs.

| Case | `stock-limit` | `size-rule-3` |
|---|---|---|
| `gain/mm.quad`, 300 s | -2.004 m^3, 139 steps | 0 m^3, 1189 steps |
| `gain/quadleak.quad` | 500 m^3, 39 steps | 10 m^3, 2710 steps |
| The other 32 cases of the script | | same results, same steps |
| The plant for 10 h | 175530 steps, 3.4 s | 175552 steps, 3.5 s |
| The plant: cells, and laws with kernels (`quad check`) | 151 and 105 | 166 and 119 |
| A tap and a drain in two kernels, from 0.1 to 0.2 m^3 | 93 steps | 139 steps |
| Three kernels drain one stock with the law of the first input | -8.0 m^3, 48 steps | 10^-9 m^3, 36909 steps |
| The first input with its knee at 0.5 m^3 | -2.002 m^3 | -2.002 m^3, not repaired |

## Open points

- **A sharp change that is not at zero.** The rule measures the distance to zero. A law of the form `(volume - floor) / (volume - floor + half)` has its sharp change at `floor`, and the stock still goes to -2.0 m^3. A second derivative of each gain repairs it in a prototype, and it makes the plant three times slower (429 cells against 154).
- **Many kernels that drain one stock to zero** stay within 2 quanta of zero, with about 120 steps for each second. The cause is the rounding of each kernel and the limit near rates of a few quanta.
- **The cost of the second input.** About 2000 of its 2710 steps are in the first second. That is the tolerance rule on a rate that grows from zero (`quad-a43`).
- **Not covered:** a stock behind a port of a model that the owner does not bind as a stock, the flows of a kernel in C in the net flow, and content in C with `qk_rate_new`.
- **A range of the stock** (`>= 0`, ADR 0023, proposed) would stop the first input at zero also. It does not help a stock with no range, and it does not help the second input.
- **A stock that a drain takes to exactly zero** (`quad-svw`). A law of the content that divides by that stock then cannot hold, and the run stops. A linear drain does the same without this rule. The project owner decided on 2026-11-26 that this is a defect of the content: a law must hold for an empty stock also. The message of `quad run` says that the stock is empty. A rate with no bound at an empty stock still has the older message of the kernel, with no word on the stock.
- **The middle of a range with zero in it still moves.** `advance` moves the middle of the range of each rate. In the inputs of the hunt that walk has a limit. For a range that comes from an input it has none. That is older than this rule.
- **One hunt** found five defects in the first form. No hunt was on the repairs yet.

## Considered options

- **A restart after a jump of a rate.** If a rate changes by much more than the tolerance in one look, the kernel starts again from one tick. A prototype repaired the second input. It did not repair the first one for each stop, and the pipe case went from 2.06 to 7.23 million steps. We rejected it.
- **A predicted change of the rate from gain × net flow.** A first-order prediction. At 0.3 m^3 the predicted step of the first input still moves 0.9 m^3, because the gain itself grows by 10^5 inside the step. It gives nothing for a gain of zero. We rejected it.
- **A second derivative of each gain.** It repairs the knee that is not at zero. The plant gets three times the cells and the time. We rejected it in this form.
- **Each kernel takes its share of the half.** With k kernels on a stock, each moves at most a half divided by k. It needs no net flow. But a tap and a drain that cancel then need 1.5 million steps where 175 are enough. The owner with the net flow replaced it.

## Consequences

- A drain by a law with a gain that follows the stock cannot take a stock past zero in one step.
- A stock with such a gain needs steps that halve it on the way to zero: about 30 steps for each factor of 10^9.
- A linear tank, a tank with a valve, and a mass on a spring have no change.
- The plant has 15 more cells and 14 more propagators.
- The kernel of the owner sees the values of the marked stocks of its loop, also of other phenomena (section 4).
