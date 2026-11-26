# Step control of the rate kernel: what we tried, what held, and what did not

Date: 2026-11-26. Scope: the work from the defect `quad-kxg` on `main` to the head of the branch `stock-limit`.

## Summary

The work started with one defect on `main`: a stock leaves its balance, because the rate kernel guesses when a change of a rate is noise. It ended with three proposed ADRs, more than 40 tickets and eight rounds of repairs. The branch `stock-limit` is right in each measured case where `main` is wrong.

The work did not converge. Six independent hunts and one check of my own each found new defects in the repairs of the round before. The count of regressions for each round stayed at about two.

Two things are clear from the whole:

- **The structure held.** The compiler derives the gains from the laws. The unit is a loop of stocks. One kernel owns the limit of a loop. A gain computes in one direction. No hunt broke one of these after its first form.
- **The guards did not.** The kernel is an explicit method: it holds each rate constant for a step. Each rule that we added guards one way in which that rate becomes wrong inside the step. There are now five such guards. Each has its own edge cases at zero, at a range, and at the limits of fixed-point numbers, and the guards interact.

So the loop of repair and hunt treats signs. The cause is in three decisions below the guards: the explicit step, the gains as fixed-point cells, and one range type for two different things. The last section lists the questions that a whole view must answer.

Nothing is on `main`, and I pushed nothing.

## Where the code is

| Branch | Head | Content |
|---|---|---|
| `main` | 84dfeef | Has `quad-kxg` (P0). |
| `rate-noise` | a7084d7 | The noise rule measures what a change moves in the stock. |
| `noise-1-compiler`, `noise-2-size`, `noise-3-response` | | Three prototypes of one evening. |
| `flow-gain` | 81e0947 | ADR 0024: the compiler gives each flow its gain. |
| `stock-limit` | b61522d for the code | ADR 0025 and ADR 0026, all repairs. 268 tests, and the run with sanitizers is clean. |

The three ADRs (0024, 0025, 0026) have the status `proposed`. ADR 0025 lists about 20 details that the project owner did not decide. ADR 0026 lists 8.

## The path, step by step

### 1. The kernel guesses (before this work, and branch `rate-noise`)

The kernel `native.rate` moves each rate times the step. A tolerance rule keeps the change of a rate small. Near a balance that rule alone lets a stock swing, so the kernel counts the turns of a rate and sets a cap. A noise rule tells a real turn from rounding.

Each guess had a defect: `quad-kxg` (a real swing counted as noise), `quad-kb8`, `quad-1ob`, `quad-ysx`, `quad-4v9`. A better noise rule on `rate-noise` repaired three of them, and a hunt found two more (`quad-txi`, `quad-lop`).

Result: did not work. The kernel does not have the fact that it needs, which is how strongly a rate follows a stock.

### 2. Three prototypes for that fact

| Way | Result |
|---|---|
| The compiler gives the fact (`noise-1-compiler`) | Passed each of 15 cases. Its prototype found the fact with a trial at run time, and the plant was 20 times slower. |
| A measure against the size of a stock (`noise-2-size`) | Passed the noise cases. It keeps the guess, adds two numbers with no source in the content, and reads a stock of another phenomenon. |
| An estimate by the kernel (`noise-3-response`) | Failed two tests. A stock behind a port went to -13071 m^3. |

The project owner chose the compiler way.

### 3. ADR 0024: the gain of a flow (branch `flow-gain`)

The compiler derives the gain of each flow from the laws, as cells and propagators. The kernel keeps its step at half of the time constant. A flow that the compiler cannot read stays watched with the old rules.

Result: the idea worked, and the unit was wrong. The first hunt found six defects. The worst: five kernels on one tank each limit the step by their own gain, and the tank diverges (`quad-c7d`). A law with a range gave no gain and no watch (`quad-vdp`). The size of a stock is zero at minus one unit (`quad-dhd`). The first step after a rest is too long (`quad-ysx`).

### 4. Research on step control

A research report compared seven techniques from the literature. Its title states its result: step control belongs to the stock. It rejected stabilized explicit methods and PI controllers, because they break hard constraints (no rollback, bit-exact runs). Quantized state systems and Patankar schemes lost as whole methods.

It recommended the compiler-derived gains as the base, with the stock as the unit. It also named a later part that we did not build. That part computes each amount from the flow at the end of the step, in integers. It is for a stiff loop at a balance.

### 5. ADR 0025: the gains of a stock (branch `stock-limit`)

The project owner approved one decision with three conditions. The compiler computes a step limit for each stock from every flow on it, and each kernel obeys it.

| Form | What it did | Result |
|---|---|---|
| First prototype | Each kernel on a stock gets the gains of the stock. Roots of products for pairs. A time grid so that kernels stop together. | Repaired the four P0 defects. Hunt 2 found seven new ones. The cells grow with the square of the kernels (31201 cells for 100 kernels). A ring needs 2.4 million steps. The grid costs 27 % to 49 % more steps. A gain law stops the run when it divides by zero. |
| Second form | Loops of stocks. One owner kernel for each loop. A bound for the largest eigenvalue. Gains compute in one direction. | Held from here on. Hunt 3 found four defects, all in numbers. A gain does not fit its cell when stocks differ by 10^8 (`quad-b26`). The second limit goes to zero (`quad-k77`). |
| Third form | The scale of a gain from the sizes of the stocks. A floor for the second limit. | Hunt 4 found four defects. The scale rule fits one family of laws and not another (`quad-qfe`). The kernel cut a large gain, and a swing grew with no limit (`quad-sab`). The floor made a damped swing grow by 44 % to 65 %. That floor was my recommendation, and it was wrong. |
| Fourth form | The kernel balances the gains by their values. The scale of a gain from its value at the start. The floor only for a swing with no damping. | Hunt 6 found that the balance stops after 8 rounds: a chain of 12 stocks takes 5 million steps (`quad-14k`). Repaired with a count that follows the loop. |

### 6. ADR 0026: the size rule

The limit of ADR 0025 assumes that a gain stays about the same inside a step. A leak that saturates breaks that: its gain grows by 10^6 near the empty tank, and the stock goes to -2.0 m^3 (`quad-lp5`). The defect is older than all of this work.

The rule: a step moves at most half of a stock whose gain follows the stock. The owner of the loop keeps it with the net flow of all kernels. The project owner allowed one exception to ADR 0009 for it: the kernel reads a copy of the value of a linked stock.

Three other repairs for `quad-lp5` failed first:

- A restart after a jump of a rate: 7.2 million steps on the pipe case.
- A predicted change of the rate: it does not repair the input.
- A second derivative of each gain: the plant is three times slower.

Result: the rule repairs both inputs. The hunt on it found six defects. One of them started the longest chain of repairs of the day:

| Round | Rule for a rate range near zero | What the next check found |
|---|---|---|
| Hunt 5 | None. | A stock with 18 decimals takes 29 million steps near zero (`quad-nlg`). The rate is a range from rounding, and its middle turns its sign at each step. |
| Round 6 | A range with zero in it is rounding. | A real range from two inequalities counts as rounding. A stock swings from -1.9 to 26.9 where 1.0 is right (`quad-xn6`, P0). |
| Round 7 | A range with zero at one end is rounding. | A real range can have zero at one end also. A stock swings from 1.82 to 2.12 where 2.0 is right (`quad-eso`). |
| Round 8 | Zero is one end, and the middle turned its sign. | No hunt ran. The stall inputs and each earlier failing input pass. |

Each form of the rule was right for its target and wrong for a neighbor. The kernel cannot tell a range from rounding and a range from the content apart, because both are one interval.

### 7. The last round (`round-8`)

Round 8 made two changes, and then the work stopped by the decision of the project owner.

- The state of the stall needs a turn of the sign of the middle (`quad-eso`). The size rule needs one saved sign for each marked stock for that. It is the first new saved state of the kernel in this work.
- A rate that only inequalities bound gave its stock no size rule, and a leak that saturates went to -2.0 m^3 (`quad-39y`, older than this work). The stock now gets the mark.

My checks on a fresh build: 268 tests pass, and the run with sanitizers is clean. The 35 cases have the same results and steps. 80 earlier inputs have the same results. One of the 80 inputs needs 49 % more steps (`stock/q2.quad`), which is the cost of the second change. No independent hunt ran on this round. By the record of the day, a hunt would find defects in it.

## The checks and what each found

| Check | On | Found |
|---|---|---|
| Earlier hunts | `main`, `rate-noise` | `quad-kxg`, `quad-kb8`, `quad-1ob`, `quad-ysx`, `quad-4v9`, `quad-txi`, `quad-lop`, `quad-a43` |
| Hunt 1 | `flow-gain` | `quad-c7d`, `quad-vdp`, `quad-dhd`, `quad-ysx` (two cases), `quad-lp5`, `quad-h4y`, `quad-zfr` |
| Hunt 2 | First prototype of ADR 0025 | `quad-z4e`, `quad-mmd`, `quad-d2t`, `quad-jy0`, `quad-phs`, `quad-bie`, `quad-nx9` |
| Hunt 3 | Second form | `quad-b26`, `quad-zl8`, `quad-k77`, `quad-2pl` |
| Hunt 4 | Third form | `quad-sab`, `quad-qfe`, `quad-x50`, `quad-tkx` |
| Hunt 5 | The size rule | `quad-kux`, `quad-nlg`, `quad-4tl`, `quad-hqx`, `quad-svw`, `quad-po1` |
| Hunt 6 | The repairs of hunt 4 and hunt 5 | `quad-xn6`, `quad-14k`, `quad-1lf` |
| My check | The repairs of hunt 6 | `quad-eso`, `quad-39y`, `quad-xn3` |

Subagents with Opus 5.5 did most repairs and each hunt. A hunter never saw the tests of the builder, and it planted defects to measure them.

## What worked

- **The compiler derives the gains from the laws.** The base idea held in each hunt. A step of half a time constant has a reason that a tool can show.
- **The loop of stocks as the unit.** A stock outside the loop is an input, with no gain and no cell.
- **One owner for each loop.** The world already stops each kernel at the earliest horizon. So one kernel reports the limit and all obey it. The general kernel interface and the world did not change, except for one index.
- **Gains that compute in one direction.** They cannot narrow a cell of the content, and they cannot stop the run. They also made the plant faster, because a gain does not wake the network in other directions.
- **The bound for the largest eigenvalue** (Collatz–Wielandt, by iteration). It needs no case for pairs or rings, and it does not depend on the sizes of the stocks.
- **Independent hunts with planted defects.** They found what the tests of the builder did not. The first count was 21 of 49 planted defects with no failing test (`quad-tdz`).
- **The size rule as an idea.** The two inputs of `quad-lp5` are right, and a linear tank has no cost.

Measured on `stock-limit` against `flow-gain`, same inputs:

| Case | `flow-gain` | `stock-limit` |
|---|---|---|
| Five kernels on one tank | 1.14 m^3, wrong | 0.2 m^3 |
| Two charges with a wire | the run stops | right |
| A tap in another kernel after a rest | 500 m^3, wrong | 5 m^3 |
| A leak that saturates | -2.0 m^3, wrong | 0 m^3 |
| A level control with two ponds | 985 to 1015, wrong | 999.999 to 1000.003 |
| The plant for 10 h | 175769 steps, 6.3 s | 175495 steps, 3.7 s |
| 100 kernels on one lake | 1701 cells, 1.2 s | 1996 cells, 0.5 s |

## What did not work

- **A guess by the kernel** from what it sees: the count of turns, the noise rule, the estimate. Each form had a case where the guess was wrong.
- **A trial at run time** for the gain: 20 times slower.
- **Each kernel computes the limit of a shared stock.** The cells grow with the square of the kernels, and a time grid costs steps.
- **The size of a stock as a scale.** "The stock and one unit" is zero at minus one unit. A ring with different sizes got a limit that was too short by the ratio of the sizes.
- **A rule for the scale of a gain cell from the sizes.** It fits one family of laws only.
- **A fixed count of rounds** for the balance.
- **A floor for the second limit of each swing.** It made a damped swing grow.
- **Each rule that sorts a range into rounding or real** from its form alone. Two forms failed, and the third has no hunt.
- **Tests by the builder as the only check.** Each round passed its own targets.
- **The loop of repair and hunt as a way to finish.** The regressions for each round: 3, 2, 2, 1, 2, and at least 1 in the last check.

## What the failures have in common

I sorted the tickets by cause, not by date. Five causes cover almost all of them.

1. **The step is explicit.** The kernel holds a rate for a step. Each guard covers one way in which the held rate is wrong. The rate changes (tolerance rule). The loop is not stable (gain limit). The loop swings (second limit). The gain changes (size rule). The gain is not known (watch). A sixth way gets a sixth guard. A loop of three stocks that swings has none today. A sharp change that is not at zero has none.
2. **A gain is a fixed-point cell in the network.** Gains of one loop differ by 30 decimals and more. The scale of the cell, the overflow, the rounding of a sum, the count of rounds: `quad-b26`, `quad-qfe`, `quad-sab`, `quad-4tl`, `quad-zfr`, `quad-14k`. The network carries values of the content, with scales from the content. A gain has no natural scale.
3. **One interval type for two things.** A cell holds a range. The range can mean "the content does not say more" or "the arithmetic rounded". The kernel moves the middle in both cases. `quad-vdp`, `quad-phs`, `quad-nlg`, `quad-xn6`, `quad-eso`, `quad-39y`, `quad-xn3`.
4. **Zero.** An empty stock, a rate of zero, a gain of zero, a stock that changes its sign: `quad-dhd`, `quad-z4e`, `quad-ysx`, `quad-lp5`, `quad-svw`, `quad-a43`. A relative measure has no meaning at zero, and most of our rules are relative.
5. **The kernel sees only its own phenomenon.** Each fact about a shared stock needs a copy cell, an owner, or an exception: `quad-c7d`, `quad-kux`, the copy of a linked stock. A kernel in C adds no gain at all.

Causes 2 and 5 come from one choice: the kernel computes the limit, and the network carries the numbers to it. ADR 0025 section 7 names the host as the long-term owner (the group mode of ADR 0009 section 9). The research report says the same.

## What is open on `stock-limit`

| Ticket | State |
|---|---|
| `quad-a43` | Very short steps near a rate of zero. Cost only. |
| `quad-k77` | A swing with little damping is right and slow: 1.1 million steps for 10 s. |
| `quad-lp5`, rest | A sharp change that is not at zero still gives -2.0 m^3. |
| `quad-xn3` | A stock with 16 or more decimals ends at -6e-11 m^3 after a drain. |
| `quad-svw` | A law that divides by a stock stops the run when a drain empties the stock. Decided: a defect of the content. |
| `quad-tdz` | Planted defects with no failing test. |
| `quad-txi`, `quad-lop` | Defects of the watch, for each flow that is still watched. |
| No ticket | A loop of three or more stocks that swings has no second limit. A kernel in C adds no gain. Content in C can give a list of rates that is not complete. |

The last form of the rule for the stall, the mark for a rate from inequalities, and the saved sign had no independent hunt.

## Questions for a whole view

These are questions, and I give no design here.

1. **Must the step be explicit?** A step that uses the flow at its end is stable for each step length. Most guards then become a matter of accuracy, and not of a stock that leaves its balance. The research report names this part, and the constraints (integers, no loss, bit-exact) allow it in a linear form. We did not try it.
2. **Who owns the step of a group of stocks?** If the host steps a loop as a group, the copies, the owner rule and the exception to ADR 0009 are not necessary. ADR 0009 section 9 plans this mode.
3. **What is a gain in the system?** A cell with a scale, a number with its own exponent, or a value that the host computes when it needs it.
4. **Can a cell tell rounding from a range of the content?** Each rule near zero needs that fact. Today no part of the system has it.
5. **What does the kernel move for a rate that is a range?** The rule is the middle. At an empty stock that rule moves a flow that is not there.
6. **What is the check for "done"?** A hunt after each repair found defects each time. A whole design needs its checks first. They are properties that hold for each input: a drain never takes a stock past zero, a balance holds, the system conserves each quantity. Random content tests them, in place of a list of cases that grows.
7. **What goes to `main` in the meantime?** `main` has a P0 defect. `stock-limit` is right in each measured case where `main` is wrong, and it has known open points and three ADRs that need a review.
