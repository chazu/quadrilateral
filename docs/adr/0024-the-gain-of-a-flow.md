---
status: proposed
---

# The compiler gives each flow its gain, and the rate kernel limits its step by the time constant

ADR 0025 (proposed) changes sections 2, 3 and 5 of this ADR: the gains are of a stock and come from the flows of all kernels. An independent hunt found defects in the form of this ADR (`quad-vdp`, `quad-c7d`, `quad-dhd`). The claim of section 3 for the first step after a jump of a rate is wrong for a tap in another kernel, and for a gain that is zero at an empty stock (`quad-ysx`).

## The problem

`native.rate` chooses its own step (ADR 0020 section 5). The author gives a tolerance, and the kernel keeps the change of a rate at about that part of the rate. That rule alone fails near a balance. The step becomes longer than the time in which the rate answers to its stock, and the stock swings with a growing size. So the kernel watches the rate. It counts the turns of the rate, and it sets a cap on the step after two turns. A noise rule tells a real turn from rounding.

The kernel guesses there, and each guess had a defect:

| Ticket | Defect |
|---|---|
| `quad-kxg` | A rate that is large, with a small part that follows the stock. A real swing was noise, and the stock left its balance. |
| `quad-kb8` | A reaction with a flow that moves less than 2 quanta in a step. Each change is noise, and another stock leaves its balance. |
| `quad-1ob` | A balance of a very small stock. One quantum up and down counted as turns. |
| `quad-ysx` | After a long rest, the first step after a jump of a rate is far too long. |
| `quad-4v9` | Inputs that turn a rate up, down and up leave a cap that never grows. |

The kernel does not have the one fact that it needs: how strongly a rate follows a stock. The laws of the content state that fact. For `outflow == base + volume / empties`, one unit of volume changes the outflow by `1 / empties`.

The project owner chose on 2026-11-25 to give the kernel that fact from the compiler. Three ways had a prototype on a branch each, with one set of 15 cases:

- The compiler way (branch `noise-1-compiler`) passed each case, also `quad-ysx` and `quad-4v9`. Its prototype found the fact with a trial at run time, which made the plant example 20 times slower.
- A measure against the size of a stock (branch `noise-2-size`) passed the cases of the noise rule. It keeps the count of turns, and it adds two numbers that have no source in the content. The kernel reads the size of a stock of another phenomenon.
- An estimate by the kernel from what it sees (branch `noise-3-response`) failed two tests, and a stock behind a port went to -13071 m^3.

The sources of the design point the same way:

- The first conversation asks "whether Triangle's type system can also serve as its simulation dependency system", and says: "If the compiler knows which facts depend on which other facts, it can potentially construct much of the simulation's incremental execution graph automatically." `quadrilateral-review-fable.md` section 8.1 lists this point as not addressed.
- "The runtime must detect the interaction before advancing past it, rather than discovering afterward that it already committed an invalid future." A count of turns sees a swing after it starts.
- The conversation wants an "explain" mode that shows "why the scheduler can't advance". A step that is half of a time constant has a reason that a tool can show.

This ADR gives the details. The section "What this ADR adds to the short form" lists each detail that the choice of the project owner did not have. Branch `flow-gain` has an implementation of all of it.

## Decision

### 1. The gain of a flow

- A flow moves a stock, and the laws can make the flow follow that stock. That is a loop.
- The flow is the rate of its interaction. For a flow of a reaction it is the ratio times the rate (ADR 0021 section 7).
- The **gain** of a flow and its stock is the change of the flow for one unit of the stock. The flow is in units of the stock for each second, so the gain is in 1/s. The gain is above zero if the flow grows with the stock, and it can be below zero.
- The **time constant** of the loop is 1 divided by the size of the gain. For the leak of `examples/tank.quad`, `outflow == volume / empties`, the gain is `1 / empties`, and the time constant is `empties`.
- A step that is longer than two time constants makes the stock swing with a growing size. That is a fact of the method (the kernel moves the rate times the step), and not of the content.
- A kernel can move more than one stock, and a flow can follow a stock that another flow of the same kernel moves. A fire burns its bed, and the heat of the fire follows the bed. So there is a gain for each flow `f`, each stock `i` that `f` moves, and each stock `j` that a flow of the kernel moves:

      gain(f, i, j) = (the change of f for one unit of j) × size(j) / size(i)

- The **size** of a stock is the stock and one unit more. The two sizes make each gain a number in 1/s. Without them, the change of a mass flow for one joule has another unit than the change of a heat flow for one kilogram. The kernel could not add the two. For `i = j` the sizes cancel, and the gain is the plain change for one unit.
- The one unit more gives an empty stock a gain. A tank with no water has the gain `1 / empties` also.

### 2. The compiler makes the gains from the laws

- The compiler first finds the direction of each law. A stock, a field with one value, and a number of a law are known. A law with one cell that is not known computes that cell. The compiler repeats this until nothing changes. An inequality computes no cell.
- Then it follows the laws from a stock to the rate and the ratio of a flow. It has a rule for the change of a sum, a difference, a product and a quotient. Each rule has a form for each direction of its law. For `volume == outflow * empties`, the law computes the outflow, and the rule is the rule of a quotient.
- It computes each change in a relative form: the change of a cell for a change of the stock by the size of the stock. A cell of that form has the dimension of the cell that it belongs to, and about its size. So the scales of ADR 0018 section 3 fit, and a small change does not round to nothing.
- The cells have paths, as an inner value of a law has (ADR 0018 section 2):
  - `<interaction>.gain.source` and `<interaction>.gain.sink` for the two stocks of the interaction itself.
  - `<interaction>.gain.source_N` and `<interaction>.gain.sink_N` for the stock number N of the kernel, if that is the stock of another interaction.
  - `<interaction>.gain.source.1` and so on for the values on the way.
- The IR has the cells and their propagators. Each propagator has a law text such as `the gain of tank.leak and tank.volume`. `quad run --show tank.leak.gain.source` shows a gain.
- The compiler makes no gain if the flow does not follow the stock.
- A phenomenon with models: the compiler follows a law of the model of the flow as each other law. The gain is then a cell of that model. A law of a model of another phenomenon is not followed. The law that connects a port to the active model is followed.
- The compiler marks a flow as **watched** if the gains do not show all that the flow follows:
  - The rate or the ratio follows a stock that a transfer of another kernel moves, and no transfer of its own kernel. A pump whose rate follows the level of another tank is such a flow.
  - The compiler cannot tell. The reasons: a law of a model of another phenomenon is on the way, the arithmetic of a gain does not fit the scales, or a field has the path of a gain.
- A cell of a conserved kind that no transfer moves is a value of the content, as the reserve of a bunker is. A flow that follows it is not watched for that reason.

### 3. The kernel keeps its step at half of the time constant

- `native.rate` reads each gain as an input, in 1/s with 12 decimals.
- It adds the sizes of all its gains. While a rate of the kernel is not zero, its step is at most 1 divided by two times that sum. This holds for each step, also the first step after a jump of a rate.
- The sum is a safe limit: no loop of the stocks of the kernel answers faster than the sum of the sizes of all gains.
- A kernel at rest (each rate is zero) has no limit from the gains, so a world at rest takes long steps.
- A gain with no value gives no limit.
- A flow that is not watched has no count of turns, no cap and no noise rule. The tolerance still sets the step when the rate changes fast.
- A watched flow keeps the rules of ADR 0020 section 5, with the count of turns, the cap and the noise rule.

### 4. The contract

- `qk_rate_new_gains` is `qk_rate_new` with three more arguments: the slots of the gains, their number, and one `watched` flag for each transfer. A gain is an `IN` slot.
- `qk_rate_new` does not change. Each of its transfers is watched, and it has no gains. So a kernel that C code makes behaves as before.
- A transfer of the IR has the cells of its gains and the flag. The text form shows them: `with the gain tank.leak.gain.source` and `watched for turns`.

### 5. What the gain does not cover

Each line is a limit of this ADR. The section "Open points" proposes a repair for each one that needs it.

- A loop through the flows of two kernels. The flow is watched, and the old rules hold, with the defects that the tickets name.
- A flow that follows a room with two models, from another phenomenon. The flow is watched.
- A kernel in C with its own step, such as `native.conduction`.
- A gain that is smaller than the scale of its cell (10^-12 per second). It rounds to zero, and the time constant is then longer than 30000 years.
- A content that swings by its laws, with no balance. The limit is for a loop that comes to a balance.
- The tolerance rule itself. Near a rate of zero, one step of rounding of the rate is a large part of the rate. The tolerance rule then makes the step very short. This defect is older than this ADR, and this ADR does not repair it.

## What this ADR adds to the short form

- The gain for each pair of stocks of a kernel, and the sizes that make it a number in 1/s (section 1).
- The size of a stock is the stock and one unit more (section 1).
- The direction of a law, and the relative form of a change (section 2).
- The paths of the cells, and that they are in the IR (section 2).
- A law of a model of another phenomenon is not followed (section 2).
- The mark `watched`, and its three reasons (section 2).
- The sum of all gains of a kernel, and the factor 2 (section 3).
- No limit for a kernel at rest (section 3).
- A flow that is not watched has no count of turns. A watched flow keeps the old rules (section 3).
- The function `qk_rate_new_gains` (section 4).
- The six cases that the gain does not cover (section 5).

## Acceptance tests

Each test is in the test set of branch `flow-gain`.

1. `examples/tank.quad`: the IR has `tank.leak.gain.source`, and its value is 0.01 per second, also for the empty tank.
2. The gain is right for a law in each direction, for a stock squared, and for a stock below the line. It is right for a ratio that follows the stock (`test_gain_from_laws`).
3. A basin with `outflow == base + volume / empties` and a large base stays at its balance, for a base of 10 and of 1000 m^3/s (`quad-kxg`).
4. The same basin with a leak that is a reaction with a trace flow, and with a flow of whole pieces, stays at its balance (`quad-kb8`).
5. The same basin with the leak in another phenomenon, through a port, stays at its balance.
6. A tank at rest for 100000 s, and then an inflow: the volume after 500 s is within 1 % of the exact value (`quad-ysx`).
7. Inputs turn a rate up, down and up. A run of 10 h after them needs less than 100 steps (`quad-4v9`).
8. A pump that follows the level of another tank is watched. A tap with a rate from the application is not.
9. A wall with a rate at a room with two models is watched, has no gain, and gives the right result.
10. A kernel from the C API with no gains behaves as before: the tests of `tests/test_rate.c` from before this ADR pass with no change.

## Measurements

Steps for one run, on `main` (commit `84dfeef`), on branch `rate-noise` (the noise rule that measures the stock), and on branch `flow-gain`. An independent reader of `rate-noise` found the cases from the fourth line down.

| Case | `main` | `rate-noise` | `flow-gain` |
|---|---|---|---|
| Basin with a large base, time constant 100000 s, 10^7 s | 45 steps, the volume goes to 4186 m^3 | 4.4 million steps, right | 237 steps, right |
| Reaction with a flow of the ratio 0, 6000 s | wrong (-3.3 m^3) | wrong (19 m^3) | 156 steps, right |
| `examples/plant.quad`, 10 h | not measured | 174354 steps, 2.3 s | 175769 steps, 6.0 s |
| Stock of whole pieces at a balance of 50 | right, but more than 60 s of run time | wrong (-5, and 1189490 for a tolerance of 50 %) | right (49 to 50) |
| Heater of 20 kW/K on a room, 200000 s | 894 steps | 2.4 million steps | 1607 steps |
| Basin in nanolitres, 40000 s | 92 steps | 12.2 million steps | 110 steps |
| Hot tank, pipe and cold tank, 12 h | 6.0 million steps | 2.1 million steps | 2.1 million steps |

The results of the plant are the same to 6 digits on the two branches.

## Open points

- **Cost.** The world runs each propagator at each boundary. The plant has 101 propagators with the gains and 37 without them, and 152 cells against 75. Its run of 10 h takes 2.6 times as long. There are two repairs. The world can run only the propagators whose inputs changed (`quad-5xe.4`). The compiler can make no cell for a gain that is a constant of the content.
- **The tolerance rule near a rate of zero.** The last line of the table, and the plant after about 24 h. A proposal: a change of a rate that stays in the range of rounding of that rate is no change. The rate cell has that range as its interval. This needs its own decision.
- **A loop through two kernels.** A proposal: the compiler makes the gains for all rate kernels of a connected set of stocks. Each kernel of the set gets the sum.
- **A room with two models.** A proposal: the compiler follows the law of each model of the other phenomenon, and makes one gain for each model.
- **Cells that nothing reads.** If the compiler cannot finish a gain, the cells on the way stay in the IR.

## Considered options

- **A measure against the size of a stock** (the second way). The smallest change. It keeps the guess, and a kernel reads a stock of another phenomenon, which ADR 0009 section 2 forbids. The project owner did not choose it.
- **An estimate by the kernel** (the third way). No new fact from outside. It needs a change to see, so a balance swings a little, and it cannot see a stock behind a port. The project owner did not choose it.
- **A trial at run time**, as in the prototype: the world gives the stock another value, lets the laws run, and reads the rate. It needs no work in the compiler. It costs two runs of all laws for each gain at each step. It is also not a fact of the content that a tool can show. We rejected it.
- **The change for one unit of the stock, and not the relative form.** It is the plain form. A cell of that form has an odd dimension, such as kelvin for each joule. Its value is small: 5 × 10^-8 for a room of 20 MJ/K. With the scales of ADR 0018 it rounds to nothing, and the gain is lost. We rejected it.
- **The relative form with the stock, and not the stock and one unit.** An empty stock then has no gain, and `quad-ysx` stays. The first build did that. We rejected it.
- **A gain only for the two stocks of the interaction itself.** The first build did that. The heat of a fire then has no gain for its bed, and the kernel has to watch it. We rejected it.
- **No count of turns at all, also for a watched flow.** The prototype did that. A loop through two kernels then has no guard. We keep the old rules for a watched flow.
- **The largest gain, and not the sum.** Two loops on one stock answer faster than each one alone. We rejected it.

## Consequences

- `quad-kxg`, `quad-kb8`, `quad-1ob`, `quad-ysx` and `quad-4v9` are repaired for a flow that is not watched. In `examples/plant.quad`, no flow is watched.
- The outputs of an example with a balance change in their last digits. The tank of `examples/tank.quad` comes to its balance from below and does not pass it.
- A world has more cells and propagators, and a run costs more (section "Open points").
- The IR text of a kernel `native.rate` has the gains of each transfer.
- A tool can say why a step has its length: the gain of a flow, and the law that gives it. EXPLAIN (`quad-5xe.3`) can use it.
- The noise rule and the count of turns stay in the kernel for a watched flow, with the defects that the tickets name.
