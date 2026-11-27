# Results of the lab for an implicit step

Date: 2026-11-26. Code: branch `implicit-lab`, directory `proto/implicit`. Read `README.md` first.

## Answer

The idea holds in the lab, with one hole that the runtime prototype found later (see "A hole that the lab hid"). One step method with one accuracy rule passes each of the 20 cases and each random check. It has no rule for an empty stock, for a swing, for a stock with many decimals, or for a rate that is a range.

The lab is a model in Python. It is not the runtime. It shows that the method works in whole numbers, and it does not show the cost in the real network.

## The cases

Each case is the model of an input that broke a guard on 2026-11-26. "Kernel" is the rate kernel of branch `stock-limit` (b61522d) on the real input. The tolerance is 1 % in each run.

| Case | Ticket | Lab: result | Lab: steps | Kernel: steps |
|---|---|---|---|---|
| A basin with a large base flow | `quad-kxg` | holds 0.2 m^3 | 1005 | 147 |
| Five drains on one tank | `quad-c7d` | holds 0.2 m^3 | 953 | 636 |
| A leak that saturates | `quad-lp5` | never below 0, ends at 0 | 566 | 1189 |
| A leak of V² after a long rest | `quad-ysx` | 10 m^3 | 1557 | 2710 |
| A linear tank after a long rest | `quad-ysx` | within 0.2 % | 645 | not measured |
| A damped swing | `quad-jy0` | at rest after 50 s | 25383 | 9359 |
| A swing with no damping | `quad-tkx` | the size never grows | 14465 | 19125, and the size grows |
| A chain of 12 stocks | `quad-14k` | the same value as the kernel | 359 | 1484 |
| A stock with 18 decimals | `quad-nlg`, `quad-xn3` | never below 0, ends at exactly 0 | 3134 | 5374, ends at 5e-12 |
| Two pumps empty a tank | (new) | the tank stops at 0, the pumps share 1 to 3 | 50 | not measured |
| A rate in a band | `quad-xn6` | holds 1.0 m^3 | 1277 | 1582 |
| The same, with no gain | `quad-phs` | holds 1.0 m^3 | 1302 | |
| Two charges with a wire | `quad-dhd` | within 0.007 C | 284 | 297 |
| A pipe and a wall for 12 h | `quad-a43` | within 2.2 % of the rise | 4667 | 2061362 |
| A pond next to an ocean | `quad-b26` | within 0.002 % | 3373 | not measured |

Each run also holds two properties at each step: no stock is below its floor, and nothing is lost.

## Random content

Each check has 25 runs with random content. Each of the 250 runs passes.

| Check | Content | Pass | Mean steps | Law reads for each step |
|---|---|---|---|---|
| Floor, nothing lost, balance, early curve | 2 to 5 tanks, rates from 0.001 to 9000 per second | 25 of 25 | 4882 | 2.2 |
| Floor, nothing lost | The same with leaks that saturate and leaks of V² | 25 of 25 | 2467 | 2.4 |
| The size of a swing never grows | Swings of two stocks, with damping from 0 to 5 per second | 25 of 25 | 23038 | 2.0 |
| A snapshot gives the same run | Tanks with leaks that bend | 25 of 25 | 3932 | 2.5 |
| Tanks with no gains | Rates from 1 to 9 per second | 25 of 25 | 4871 | 6.0 |
| Tanks with gains wrong by 0.01 to 100 | The same | 25 of 25 | 4097 | 9.2 |
| Tanks with gains of the wrong sign | The same | 25 of 25 | 4295 | 9.7 |
| Leaks that bend, no gains | The same | 25 of 25 | 2887 | 6.5 |
| Leaks that bend, gains of the wrong sign | The same | 25 of 25 | 2701 | 12.0 |
| Swings with no gains | As above | 25 of 25 | 23047 | 3.4 |

The content with no gains or wrong gains has rates in a small range. With no right gain the step is as short as the fastest rate, as for an explicit step, and a stiff system then needs too many steps for a lab in Python. So the lab shows that wrong gains give right results. It does not measure their cost for a stiff system.

## What the lab shows

**One method covers the five guards.** The lab has no gain limit, no second limit for a swing, no size rule, no watch, and no state of the stall. A step that is too long fails its trial, and the stepper halves it.

**A wrong gain costs steps and no result.** The laws check each trial. The random checks ran with no gains, with gains wrong by a factor of 0.01 to 100, and with gains of the wrong sign. A rate from inequalities has no gain today (`quad-phs`, `quad-39y`): in the lab that case needs twice the law reads and no new rule.

**A stiff loop at a balance takes long steps.** The pipe case needs 4667 steps where the kernel needs 2 million. A random system with rates from 0.001 to 1000 per second runs 120000 s in about 5000 steps. An explicit step needs about 10^8 steps for that.

**The limiter is for a law that does not follow its stock.** Two pumps with constant rates take the tank to -3 m^3 with the limiter off, and to exactly 0 with it on. A leak that saturates stays at or above zero with the limiter off, but only because its tank has a floor: see the next section.

## A hole that the lab hid

Each tank of the lab cases has a floor of zero, and the lab holds each trial state at the floor. So the lab never tested a leak that saturates with no floor.

The runtime prototype did (2026-11-26, branch `group-step`). With no floor and one stop of 300 s, the leak `most × V / (V + half)` ends at -2.0 m^3, in the prototype and in the lab (`python3 cases.py mm-nofloor`). The cause:

- The step equation `V1 = V0 + h × f(V1)` has two solutions for a long step. The second one is on the other side of V = -half, where the law divides by zero.
- The laws agree at the second solution, and the net flow there is the same as at the start. So the trial holds and the accuracy rule passes.
- No test that reads the laws only at the start and at the end can see the difference.

The cure is in the runtime and not in the lab: the network can read the laws over the whole path of a step, because a stock cell can hold a range. Over a path that crosses V = -half the rate has no bound, and the stepper then takes a shorter step. ADR 0027 has this as the path check. The lab cannot model it, because its laws take one value for each stock.

**A swing does not grow.** The method damps a swing a little: a free swing keeps 96.5 % of its size after 3.2 turns. The explicit kernel makes the same swing grow.

## What the lab found that I did not expect

1. **A quantum of a fast stock is large for its flows.** A stock at its balance with a gain of 1000 per second and a step of 0.1 s: one quantum of the stock changes its flow by 100 quanta in the step. A trial at whole quanta then never agrees with the laws. The stepper needs a part of the stock below one quantum, and it takes the rates there from the gains. To keep "a wrong gain costs no result", the laws must confirm those gains first: the stepper reads the laws one quantum next to the state (a probe). Without this, the steps of a stiff system stayed between 5 and 100 times the fastest time constant.
2. **The width of a range cannot be an allowance.** With the width of a rate range as an allowance, a band of ±0.02 m^3/s let a step of any length pass, and a balance was wrong by 35 %. The lab allows only half a quantum of each rate cell. A range that is only rounding then costs law reads (6 for each step in the case with 18 decimals), and no result. So the question "rounding or content" is now a question of cost only.
3. **The accuracy test must use what the stocks moved.** A test on the raw net flow fails for a fast stock at a balance, for the same reason as point 1. The lab compares the net flow of a stock in this step and in the step before. That is state: one number for each stock, and the length of the last step.
4. **A stock below one quantum is invisible to the laws.** In the chain of 12 stocks, the second stock holds 2.5 × 10^-13 m^3 with a quantum of 10^-9. The laws read 0 there. The lab and the kernel of today give the same value, and the value for real numbers is 50 % larger. That is a property of the scales of the content, and no step method changes it.
5. **The limiter belongs to the trial.** With the limiter only after the trial, an empty tank with a pump took one step for each tick.

6. **A gain that is too large costs more than no gain.** With gains 100 times too large, each step was 100 times shorter than with no gains, and 13 of 36 random runs did not end in 45 s. The stepper now tries a trial with no gains after a trial with the gains failed. Wrong gains then cost at most what no gains cost.

Each of these six came from a failing check in the lab, and each cure is a part of the method for each content. None is a rule for one input.

## What it costs

- **Law reads.** 2 to 3 reads of all laws for each step in most cases. The pipe case needs 5, and the case with 18 decimals needs 6, where a rate is a rounding range. With no gains or wrong gains the random content needs 6 to 12. The kernel of today needs one.
- **Steps for a smooth run.** The basin needs 1005 steps where the kernel needs 147. The kernel is wrong by 5.5 % of the change at 100 s there, and the lab by 0.14 %. With a tolerance of 20 % the lab needs 130 steps and is wrong by 1.7 %.
- **Steps for a swing.** The damped swing needs 2.7 times the steps of the kernel. The method is of the first order, and a swing needs about 100 steps for each turn at 1 %. A method of the second order would need fewer. The lab did not try one.
- **A linear solve** for each trial, of the size of the group.

## What the lab does not show

- **The runtime.** A group step needs the laws at a trial value of each stock of the group, with no commit. The world of `stock-limit` has no call for that. The prototype of 2026-11-25 on branch `noise-1-compiler` had a trial of one stock in `src/world.c`, so the network can do it.
- **The gains as cells.** The lab has gains as formulas with 9 digits. The gains of the compiler are cells with scales, and they had defects of their own. In this method a wrong gain costs only steps, so those defects lose most of their weight. The lab did not test the real cells.
- **Models, switches, reactions with ratios, kernels in C.** A kernel in C that moves a stock of a group (the wall of `examples/thermal.quad`) must report its rate, or the group has a flow that the stepper cannot see.
- **The arithmetic in C.** The solve keeps 62 bits, and the lab uses exact fractions around it. A build in C needs a fixed form for each of those numbers.
- **The size of a group.** The lab has groups of 1 to 12 stocks. The solve grows with the cube of the group.
- **Bit-exact runs across stops.** Two runs with the same stops are equal, and a snapshot gives the same run. A run with other stops gives other steps, as today.

## Decisions that a build in the runtime needs

1. The host steps a group of rate kernels as one system. ADR 0009 section 9 plans this as the second mode of the kernel interface (the flag `QK_RATES`).
2. The world can read the laws at a trial state.
3. A stock has a floor from the range of its field (ADR 0023, proposed).
4. The meaning of the tolerance: the net flow of a stock changes by at most the tolerance from one step to the next.
5. What happens to a law that the limiter overrules: the pump of the case above says 0.03 m^3/s and moves nothing.
