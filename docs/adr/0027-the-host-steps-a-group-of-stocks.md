---
status: proposed
---

# The host steps a group of stocks as one system, with the flow at the end of the step

## The problem

The kernel `native.rate` holds each rate for a step and moves the rate times the step (ADR 0020 section 4). A rate that follows a stock changes inside the step, so a long step moves too much. ADR 0020, ADR 0024, ADR 0025 and ADR 0026 each added a guard that keeps the step short enough: the tolerance rule, the watch of a rate, the limit of the gains, the second limit of a swing, the size rule, and the state of the stall.

Six independent hunts and eight rounds of repairs on 2026-11-26 did not converge. Each check found about two new defects in the repairs before it. The report `docs/reports/2026-11-26-step-control-of-the-rate-kernel.md` sorts the tickets by cause. The first cause is the explicit step: each way in which a held rate is wrong needs its own guard, and each guard has its own edges.

The project owner stopped the loop of repair and hunt on 2026-11-26 and asked for a view of the whole problem.

## What the sources say

The first conversation (`Brigadoon Triangle Language (2026-11-20).md`) states the need and gives the duty to the runtime:

- "If they share conserved quantities, they need a coordinated transfer mechanism." (line 523)
- "Independent phenomena can run concurrently. Strongly coupled phenomena may need to execute together, or use an iterative numerical solver." (line 545)
- "The runtime establishes boundaries when interactions require mutually consistent state." (line 543)
- "the runtime must detect the interaction before advancing past it, rather than discovering afterward that it already committed an invalid future." (line 1065)
- A phenomenon can declare "that its predictions are accurate to within a specified tolerance." (line 1055)
- "I'd give each propagation context an explicit validity epoch or immutable state version." (line 1400)

It names FMI as "the most obvious architectural fit" (line 1344), with its modes "model exchange, co-simulation, and scheduled execution" (line 1346). On a solver it says: "keep it behind a generic evaluator interface" (line 1359). It keeps weak coupling apart: "if the coupling is weak enough, perhaps the runtime can safely run them at different fidelity levels" (line 527).

ADR 0009 section 9 took the two modes of FMI. It reserves the flag `QK_RATES` for a kernel that "reports the rates of change of its slots and does not advance itself", and it says that the host "groups tightly coupled rate kernels and solves each group as one system".

The conversation points to SUNDIALS for the solver. SUNDIALS decides in floating point. ADR 0001 and ADR 0004 ask for whole-number transfers and for the same state, bit for bit, on each platform. The conversation has no such rule. So this ADR does not take SUNDIALS for the transfers (see the considered options).

## The decisions of the project owner

The project owner decided these five points on 2026-11-26:

1. The host steps a group of connected stocks as one system. The runtime finds the groups, the host owns the protocol, and the solve sits behind an interface that another method can replace.
2. The world can read the laws at a trial state, with no commit.
3. A stock has a floor only where the content states it, as in `volume: %volume & >=0m^3`. There is no default and no guess.
4. The tolerance means: the net flow of a stock changes by at most the tolerance from one step to the next.
5. When the limiter overrules a law, the run goes on, and the world reports the stock and the flow.

The owner asked on the same day if the rule of whole-number transfers should change, so that SUNDIALS fits. The answer of this ADR is that the rule stays and that the stepper is our own code (section 5 and the considered options). The owner went on with that answer.

Each other point of this ADR is a detail that the owner did not decide. The section "What this ADR adds to the short form" lists them.

## Decision

### 1. The group

- A **flow** is a transfer of a kernel `native.rate`: a rate, for a reaction a ratio, a source stock, a sink stock, and a tolerance.
- A **group** is a set of stocks and the flows that move them. Two stocks are in one group if a flow moves both, or if a flow on one follows the other. A stock that no flow of the group follows is in the group as an end of its flows only.
- A flow of a model is in its group only while the model is active.
- The host steps each group. A kernel `native.rate` reports its rates and does not advance itself. That is the mode `QK_RATES` of ADR 0009 section 9.
- A kernel in C keeps `predict` and `advance`. Its coupling to a group is explicit, as ADR 0009 section 9 says for the first mode.

### 2. The step

For a step of the length h, the state at the end is V1 with

    V1 = V0 + h × f(V1)

where f is the net flow of each stock from the laws. Each flow moves its rate at the end state times h.

1. **A trial.** The stepper proposes a state at the end. It reads the laws at that state and makes the proposal better, for a small fixed count of rounds. The gains of ADR 0024 and ADR 0025 help it to find the state.
2. **The laws decide.** A trial holds only if the laws at the end state agree with it, within the allowance of section 5.
3. **The accuracy rule.** The step is short enough if the net flow of each stock changed by at most the tolerance from the step before (decision 4).
4. **The path check.** The laws must have a bound over the whole path of the step. The world gives each stock of the group the range from its start value to its end value, runs the laws, and reads each rate. If a rate has no bound over that range, the trial fails. See section 3a.
5. **No rollback.** If a trial does not hold, or if a check fails, the stepper tries a shorter step. Nothing is committed before a trial holds. This is the "detect before advancing" of the first conversation.
6. **One tick is the shortest step.** If no trial holds at one tick, the stepper moves the rates of the start for one tick.

A step that is too long is less exact. It does not make a stock leave its balance, and it does not make a swing grow.

### 3. The read of the laws at a trial state

The world can give each stock of a group a trial value, run the laws, and read each rate and each gain. It then puts the stocks back. A trial makes no entry in the change log, and it does not change the number of the epoch. A contradiction in a trial is a failed trial and no error of the run.

The other kernels never see a trial state. They predict and advance with the state at the start of the step.

### 3a. Why the path check is necessary

For a long step the equation of section 2 can have more than one solution. The leak `most × V / (V + half)` has a second one on the other side of V = -half, where the law divides by zero. The laws agree at that solution, and the net flow there is the same as at the start. So the trial holds, the accuracy rule passes, and the stock ends at -2.0 m^3 where the exact curve never passes zero. This is the defect `quad-lp5` again, in the new method.

No test that reads the laws only at the start and at the end can see the difference. The network can read the laws over the whole path, because a cell holds a range. For that leak with half = 0.001 m^3 the network gives:

| Range of the volume | Rate |
|---|---|
| -2 to 1 m^3 (through V = -half) | no bound |
| 0.0001 to 0.36 m^3 | 0 to 3.273 m^3/s |
| 0 to 1 m^3 | 0 to 10 m^3/s |

A path with no bound for a rate crosses a place where the laws have no value. The check is for each content, and it needs no floor in the content.

A gain with no bound over the path counts as a missing gain, and it does not fail the trial.

### 4. A gain helps, and the laws check

- A gain is a hint for the trial. A gain that is missing or wrong makes a trial fail, and the stepper then takes a shorter step. It cannot make a flow that the laws do not show.
- **Below one quantum.** The laws can be read only at whole quanta. A fast stock at its balance needs a part of its move below one quantum: one quantum of it changes its flows by more than a long step allows. The stepper takes the rates there from the gains. It does so only for a stock whose gains the laws confirmed in the same trial: the stock moved by whole quanta and the gains predicted what the laws then said, or a probe read the laws one quantum next to the state.
- **A trial with no gains.** After a trial with the gains failed, the stepper tries one with no gains. So wrong gains cost at most what no gains cost.
- So the gains of ADR 0024 and ADR 0025 stay, as cells that the compiler makes. Their limit, their owner, their balance and their second limit are not necessary for a group.

### 5. Whole numbers, and what a test allows

- A flow moves whole quanta, to the nearest quantum, and keeps the part below one quantum as a carry. Stocks change only by transfers, as today.
- The arithmetic of the stepper uses numbers with a whole-number mantissa and an exponent, with a fixed rounding. No floating point decides what moves. So the same inputs give the same state on each platform (ADR 0004).
- The solve does not need to be exact. The laws check each trial, and the transfers are whole numbers, so a poor solve costs a trial and no result.
- **The allowance** of a stock in a test is the sum of three parts: half of the tolerance times the move of the stock in the step, one quantum and one more for each flow on the stock, and half a quantum of each rate cell on the stock times h.
- The width of a rate range is not a part of the allowance, with one exception. A range can be the rounding of an inner value, or a band that the content states. The stepper cannot tell the two apart, and the compiler can.
- **The mark of the compiler.** A flow is exact by its laws if its rate and its ratio are functions of stocks, of constants and of fields with one value, by equations with a direction. An inequality, a condition, a field with a range or with no value, a cell that a kernel writes, or a law of another model on the way ends the mark. The range of such a rate is rounding and nothing else. For a flow with the mark, half of the width of its range times h is in the allowance, where a flow with no mark has half a quantum of its rate cell times h.
- The stepper moves the middle of a rate range, as today.

### 6. The floor and the limiter

- A stock has a floor if its field states one (decision 3).
- **The limiter.** In one step a stock with a floor gives at most what it has above the floor and what the step brings in. Each outflow of the stock gets smaller by the same part. The limiter is a part of the trial: the state at the end is the state after the limiter.
- When the limiter makes a flow smaller, the law of that flow does not hold for the step. The run goes on, and the world reports the stock and the flow (decision 5).
- The limiter is for a flow whose law does not follow the stock, such as a pump with a constant rate. A flow that follows its stock to zero stays on the right side of zero by the path check of section 3a, with no floor in the content.

### 7. The order in one step of the world

1. Each kernel that is not in a group predicts, as today. The earliest horizon is a limit for the step.
2. The stepper of each group finds a step with trials, at most as long as that limit.
3. The world puts each stock back to the start of the step.
4. Each other kernel advances to the end of the step.
5. The stepper stages the amounts of its flows as transfers.
6. The world commits, starts the next epoch, and runs the laws, as today.

### 8. State

A group keeps the carry of each flow, the length of its last step, and for each stock the net flow in the step before. This state is in the snapshot and in the hash of the world. A change from outside drops the net flow of the step before: an input, a switch of a model, a start or an end of an instance. The first step after it compares with the net flow that the laws give at the start.

### 9. What this replaces

When this ADR is accepted and built, a group needs none of these:

- The limit of the gains, the owner of a loop, the balance of the gains, the second limit and its floor (ADR 0025 sections 2, 3 and 5).
- The size rule and the state of the stall (ADR 0026).
- The watch of a rate, with its count of turns, its cap and its noise rule (ADR 0020 section 5, ADR 0025 section 4).
- The copy of a gain or of a linked stock for a kernel of another phenomenon (ADR 0025 section 3, ADR 0026 section 4).

The gain cells of ADR 0024 and ADR 0025 stay, and the pass of the compiler that makes them.

Until then the branch `stock-limit` keeps the kernel with its guards.

## What this ADR adds to the short form

The short form is the five decisions of the owner. Each point below is more than that.

- The definition of a group, and that a stock outside each loop is in a group only as an end of its flows (section 1).
- The form of the step: the flow at the end of the step, found by trials with a fixed count of rounds (section 2).
- One tick with the rates of the start as the last resort (section 2).
- A trial does not change the number of the epoch and makes no entry in the change log (section 3).
- The path check: the laws must have a bound over the range from the start to the end of each stock (sections 2 and 3a).
- The gains are hints, and the three rules for them: confirmed below one quantum, the probe, and the trial with no gains (section 4).
- Amounts to the nearest quantum, and a carry of at most half a quantum (section 5).
- The form of the numbers in the stepper (section 5).
- The three parts of the allowance, that the width of a range is not in it, and the mark of the compiler for a flow that is exact by its laws (section 5).
- The limiter makes each outflow smaller by the same part, and it is a part of the trial (section 6).
- The order in one step of the world, and that a kernel in C stays in the explicit mode (section 7).
- The state of a group, and what drops the net flow of the step before (section 8).
- The list of what a group does not need (section 9).

## Evidence

### The lab

A lab in Python (`proto/implicit` on branch `implicit-lab`) models stocks in quanta, rates in cells, and one stepper for all stocks. `proto/implicit/RESULTS.md` has the details.

- 20 cases from the worst inputs of the hunts pass, with one method and no rule for a case.
- 250 random runs pass: tanks with rates from 0.001 to 9000 per second, leaks that saturate, leaks of V², swings, a snapshot, and each of them with no gains, with gains wrong by a factor of 0.01 to 100, and with gains of the wrong sign.
- At each step of each run, no stock is below its floor and nothing is lost.
- Each tank of the lab has a floor, and the lab holds each trial at the floor. So the lab hid the second solution of section 3a. The runtime prototype found it, and the lab shows it with `python3 cases.py mm-nofloor`. The lab cannot model the path check, because its laws take one value for each stock.

| Case | Lab | Rate kernel of `stock-limit` |
|---|---|---|
| A leak that saturates (`quad-lp5`) | never below 0, 566 steps | 1189 steps |
| A stock with 18 decimals (`quad-nlg`, `quad-xn3`) | ends at exactly 0, 3134 steps | ends at 5e-12, 5374 steps |
| A swing with no damping (`quad-tkx`) | the size never grows | the size grows |
| A pipe and a wall for 12 h (`quad-a43`) | 4667 steps | 2061362 steps |
| A basin with a large base flow (`quad-kxg`) | 1005 steps, wrong by 0.14 % of the change at 100 s | 147 steps, wrong by 5.5 % |
| A damped swing (`quad-jy0`) | 25383 steps | 9359 steps |

The cost in the lab: 2 to 3 reads of all laws for each step in most cases, up to 6 where a rate is a rounding range, and 6 to 12 with no gains or wrong gains. The rate kernel needs one.

The lab is a model. It does not have kernels, ports, models, reactions, a kernel in C, or the network of propagators.

### The runtime

A prototype is on branch `group-step` (3ff066d, merged into `implicit-lab`). It is behind a switch that is off by default: `quad run --group`, or `qi_instantiate_group`. The stepper is `src/group.c` (783 lines) behind the interface of `src/group.h`, and the world gives it the read of the laws at a state.

With the switch off nothing changes: the 268 earlier tests pass with no change, and 35 measured cases are identical to the branch `stock-limit`. All 280 tests pass, also with sanitizers.

What the prototype has: the flows of each kernel `native.rate` as one group of the world, the gains of each flow with the sizes of its stocks from the IR, the read of the laws at a trial state by a staged epoch with the same number, the path check, the part below one quantum with confirmed gains and the probe, the trial with no gains, the limiter with the floor from the content, the report of an overruled law, the state of the group in the snapshot and in the hash, and the mark of the compiler.

**Properties.** A check of each boundary from the change log, on a fresh build:

- In the 35 cases with the switch on, no stock is below zero at a boundary, apart from four cases whose stocks have a sign by their content.
- The six inputs of the second solution of section 3a end at 0 and are never below zero, with no floor in the content: `hunt5/m4`, `hunt5/m5`, `hunt5/mix18`, `gain/mm` and `hunt7/mmoneside` with one long stop, and `hunt7/mmmost`. Before the path check they ended at -2.0 to -2900.
- With `& >=0m^3` in the content, the stock with 18 decimals ends at exactly 0 in 1574 steps. The rate kernel ends at 5 × 10^-12 m^3 and is at -7 × 10^-11 m^3 between its stops.
- Two pumps with constant rates empty a tank: the tank stops at exactly 0, the pumps share the last water by their rates, and the world reports each overruled flow.
- A growth law `pop × (1 - pop / cap) / k` goes to `cap` and is never negative, also with one long stop (measured by the builder).
- Each input that ends gives the same hash in two runs with the same stops, and a snapshot gives the same run (tests of the builder).

**Steps.** Rate kernel of `stock-limit` against the group step, same input and same stops:

| Input | Rate kernel | Group step |
|---|---|---|
| A pipe and a wall for 12 h (`noise/pipe.quad`) | 2061362 | 50349 |
| A rate between two inequalities at a balance (`stock/q2.quad`) | 649791 | 1407 |
| A swing with a damping of 10^-5 per second (`hunt3/osc2-1e-5.quad`) | 1111126 | 8006 (builder) |
| A pond next to an ocean (`hunt3/nog-leak.quad`) | 400717 | 1415 (builder) |
| A loop through three kernels (`control`) | 9712 | 5867 |
| A leak that saturates (`gain/mm.quad`) | 1189 | 562 |
| The plant for 10 h | 175495 | 143180 |
| A basin with a large base flow (`rate/through.quad`) | 147 | 1041 |
| Five drains on one tank (`gain/multi.quad`) | 636 | 949 |
| A dose with a coarse inner value (`noise/dose.quad`) | 110 | 362 |
| A heater next to a wall in C (`noise/thermowall-20000.quad`) | 1603 | 18089 |
| Three drains with a coarse inner value (`gain/multi3.quad`) | 409 | 17922 |
| A level control with two ponds (`stock/cascade2.quad`) | 22260 | 111582 (builder) |

Each result in this table is right in both columns, within the tolerance. The basin and the five drains need more steps because the group step keeps the tolerance on the transient, as in the lab.

**Cost.**

- The plant needs 22.4 s with the switch on and 3.7 s with it off. A step needs 5.8 epochs: about 3 trial reads, 1 path read and 1 epoch that puts the stocks back. Each epoch runs all laws of the world.
- 63 % of the steps of the plant end at the horizon of a wall in C, and 19 % of its trials fail the accuracy rule.
- 100 kernels on one lake (`stock/many-100.quad`) need 175 steps and 5 s: more than 95 % of the time is the dense solve for 101 stocks.

**What the prototype does not reach.**

- **A stock with 16 or more decimals and no floor stalls** (`hunt5/sat18`, `sat-16`, `lin18`). Near zero the laws give the rate as a rounding range, and its middle moves 500 quanta in one tick where the stock has 1. No trial holds, also at one tick, and the stock turns between 1 and -499 quanta with no end. With a floor in the content the three inputs end at exactly 0.
- **A coarse inner value of a law costs steps.** In `gain/multi3.quad` the cell of `volume / empties` has a quantum of one stock quantum for each second. The laws at a trial state then differ from the trial by a few quanta, and the solve turns between two whole quanta. The mark of the compiler cut the steps of `noise/dose.quad` from 1165 to 362, and it cut those of `gain/multi3.quad` by 8 % only.
- **A rule that the builder tried and did not keep.** A trial holds at the state of the start if its residual is within the allowance. It ended the stall and cut `gain/multi3.quad` to 991 steps. It also took `hunt6/netscale0.quad` to -1.9 × 10^-4 m^3, so it is not in the code.
- **A stock of whole pieces** (`noise/pieces.quad`) is at 49 and at 51 at single stops, where its balance is exactly 50 (`quad-txi`). That is inside the allowance of one quantum and one for each flow.
- **A kernel in C on a stock of a group** is explicit. That is the cost of the pipe case and of the heater case.
- **A stock behind a port of the active model** is an error when the group is made.

The two first points have one cause, and it is not in the step method: the laws answer only at whole quanta, and an inner value of a law can have a quantum that is large for its flow. See the open points.

## Acceptance tests

The tests are properties. Each holds at each step of a run, for each content.

1. A stock with a floor is never below its floor.
2. Nothing is lost: the total of a conserved kind changes only by the flows that are not conserved.
3. A system with a balance comes to it and stays there, within the tolerance.
4. The size of a swing with no source never grows.
5. Two runs with the same stops give the same state, and a snapshot gives the same run.
6. Properties 1 to 5 hold with no gains and with wrong gains. Only the count of the reads of the laws and of the steps changes.
7. A random content tests each property: tanks, pipes, taps, drains, leaks that bend, and swings, with rates over six decimals and more.
8. Each input of the hunts of 2026-11-26 holds its result (`tests/data/boundary`).

## The state of the proof

Shown, in the lab and in the runtime:

- One method with one accuracy rule holds a balance, keeps a swing from growth, and takes long steps for a stiff loop at a balance.
- A wrong or missing gain changes the cost and no result.
- The path check keeps a stock on the right side of a place where a law has no value, with no floor in the content.
- The limiter holds a floor that the content states, and the world reports it.
- The whole numbers stay: transfers in quanta, the same hash for the same run, a snapshot.

Not shown:

- A stock with 16 or more decimals with no floor in the content: the prototype stalled. ADR 0028 ends the stall (see the next section).
- A cost near the rate kernel: the plant was 6 times slower, and three ordinary inputs needed 5 to 44 times the steps. The next section has the numbers of today.
- Models with a stock behind a port of the active model, and a kernel in C inside a group.

So the acceptance tests 1 to 6 hold in the prototype for the content that it supports. Test 8 fails for three inputs with no floor.

## After ADR 0028 and the speed work (2026-11-27)

The build of ADR 0028 and three speed changes are on `main`. The stepper did not change. `docs/step-method-open-problems.md` has the full results.

- The three inputs with 16 or more decimals end at exactly 0, with no floor in the content. So acceptance test 8 holds for them.
- `gain/multi3.quad` needs 1037 steps (17922 before). `noise/dose.quad` needs 1268 steps (362 before): the step follows the curve to its end.
- The heater input (18089 steps) and the plant (143191 steps) keep their step counts. Their cost is the kernel in C next to the group.
- The plant for 10 h needs 12.0 s with the group step (22.2 s before). The rate kernel needs 3.13 s. So the group step is 3.8 times slower, where it was 6 times.
- An epoch now runs only the laws that a changed cell can reach. For the plant that saves 27 % of the law runs: most laws read a stock that moves in each step.
- A step reads the laws about 6 times. The path check and the read after it are the large ones: each runs about 85 % of the laws.

## Open points

- **The scales of the inner values of a law.** This is the cause of the stall, and of the step count of the input with three drains. ADR 0028 (proposed) has the measurement: with finer inner values the three inputs end at 0, and `gain/multi3.quad` needs 1037 steps where it needs 17922. It is not the cause of the step counts of the heater, of the ponds, or of the plant: those do not change. In `hunt5/sat18.quad` the product `most * volume` is an inner cell with 12 decimals, where the volume has 18. With `most` at 0.01 m^3/s the law cannot tell two volumes below 10^-10 m^3 apart. In `gain/multi3.quad` the quotient `volume / empties` is an inner cell with 9 decimals, which is one quantum of the stock for each second, where the rate cell has 15 decimals (`quad ir` shows both). The rate kernel has the same input and hides the effect, because it reads the laws only at the start of a step. ADR 0028 proposes an inner value with 18 digits and a scale that follows the value. It changes the IR of each content.

- **The cost of the reads.** A trial runs all laws of the world. The lab counts 2 to 6 trials for each step. A read of only the laws that a group needs is the incremental evaluation that the research report names. This ADR does not have it.
- **Wrong gains in a stiff system.** With no right gain the step is as short as the fastest rate, as for an explicit step. The results are right. The lab did not measure the cost.
- **A swing costs steps.** The method is of the first order. A damped swing needs 2.7 times the steps of the rate kernel at a tolerance of 1 %. A method of the second order in the same form would need fewer. The interface of decision 1 allows it.
- **A stock below one quantum is invisible to the laws.** In `hunt6/chain12-9t.quad` a stock holds 2.5 × 10^-13 m^3 with a quantum of 10^-9. The laws read 0, and the result differs from the result for real numbers by 50 %. The rate kernel gives the same value. No step method changes this: it is a property of the scales of the content.
- **A kernel in C on a stock of a group.** Its flow is not in the trial. The coupling is explicit, with the error of the first order that ADR 0009 section 9 names. A kernel in C can report its rates with `QK_RATES` later.
- **The size of a group.** The solve grows with the cube of the count of the stocks. The lab has groups of 1 to 12 stocks.
- **A run with other stops gives other steps**, as today.
- **The meaning of the tolerance changes.** Today it bounds the change of each rate. In practice the limit of the gains decides the step of a flow with a large base, and the result is less exact than the tolerance says. With decision 4 a smooth run takes more steps and is more exact. An author who wants fewer steps gives a larger tolerance.

## Considered options

- **More guards for the explicit step.** The path of ADR 0024, ADR 0025 and ADR 0026. It is right in each measured case where `main` is wrong. It did not converge, and a loop of three stocks that swings and a sharp change that is not at zero still have no guard.
- **SUNDIALS as the solver.** The first conversation names it. It decides in floating point, it keeps a history that a snapshot cannot restore in a simple way, and it expects laws that answer at each real value. Our laws answer at whole quanta, with rounding ranges. We rejected it for the transfers. An evaluator with SUNDIALS inside can sit behind the interface of decision 1 later, for content that does not need bit-exact runs.
- **Stocks as floating point.** SUNDIALS then fits directly. Exact conservation, bit-exact runs and exact snapshots are lost, and the cells, the scales and the network are all built on whole quanta (ADR 0001). The owner kept the whole numbers.
- **The step with the gains only, with no read of the laws at the end.** One solve for each step, and no trial. It is right while the gains are right and stay the same inside the step. A leak of V² from an empty tank has a gain of zero at the start, and the step is as wrong as today. A wrong gain makes a wrong result. We rejected it.
- **The width of a rate range as an allowance.** In the lab a band of ±0.02 m^3/s then let a step of any length pass, and a balance was wrong by 35 %. We rejected it.
- **A test of the raw net flow for the accuracy.** It fails for a fast stock at a balance, because one quantum of the stock changes its net flow by a large amount. The lab compares what the stocks moved in two steps.
- **A floor for each volume and each mass by default.** It hides the second solution of section 3a for those kinds. The owner decided that a floor comes only from the content (decision 3). The path check needs no floor.
- **The limiter after the trial.** In the lab an empty tank with a pump then took one step for each tick. The limiter is a part of the trial.

## Consequences

- One method with one accuracy rule replaces five guards.
- The world gets a read of the laws at a trial state, and each step of a group costs more than one run of the laws.
- A wrong gain costs steps, and no result. The defects of the gain cells lose most of their weight.
- A stiff loop at a balance takes long steps.
- The kernel `native.rate` does not advance itself. Each fact about a shared stock is in the host, so the owner rule and the copies for a kernel of another phenomenon are not necessary.
- Results change: a smooth run is more exact and takes more steps at the same tolerance, and each expected value of a test of the rate kernel needs a check.
- The meaning of the tolerance changes (ADR 0020 section 5).
