---
status: accepted
---

# A law in an `if` block holds while its condition is true, and a law can use the functions of `math`

## The problem

A law is one equation or one inequality with `+`, `-`, `*` and `/` (ADR 0018). It cannot state a rule with two cases. An example: "the heater uses its full power while the part is cold, and no power while it is warm".

The four examples of 2026-11-29 needed such rules. They have no rooms and no walls: `examples/predators.quad`, `examples/reactor.quad`, `examples/satellite.quad` and `examples/tribe.quad`. They state each rule with two cases as arithmetic. The satellite has this type for one decision:

```cue
#Switch: {
    in:  %temperature @derived
    at:  %temperature
    q:   %ratio
    q4:  %ratio
    q16: %ratio
    q64: %ratio
    out: %ratio
    compare: .q == .in / .at
    fourth:  .q4 == (.q * .q) * (.q * .q)
    more:    .q16 == (.q4 * .q4) * (.q4 * .q4)
    most:    .q64 == (.q16 * .q16) * (.q16 * .q16)
    decide:  .out == (.q64 * .q64) / (.q64 * .q64 + 1)
}
```

The type has three costs:

- Five laws say what one condition says, and a reader cannot see the condition.
- The result is not exact. Near the limit, the heater runs at a part of its power.
- The satellite has four of these switches, so it has 20 laws more. It needs 18 s for 12 hours.

The other examples have weaker forms of the same thing:

- The reactor uses the scarcer of two gases. It writes the product of the two amounts over their sum.
- A valve gives the smaller of two flows: its setting, and what the tank can give. It writes a quotient.
- The speed of the catalyst is an exponential of the temperature. The reactor writes a fifth power as four products.

The only other place for a rule with two cases is C. A change of model needs a map kernel in C (`quad-50j`). So a rule of the simulated world is in arithmetic that hides it, or it is in a kernel.

## What the sources say

I checked each point on 2026-11-29, in the code of commit `a075555`.

- **The design document.** Section 1: the author describes what happens and what must stay true, and the compiler and the runtime select how to execute it. Section 6.2: an applicability condition is a constraint. Section 10.2: a model predicts the time at which a value crosses a threshold.
- **A law can compute a truth value now** (ADR 0022 section 4). In a test, `sense: .cold == (.temperature < 283K)` made `cold` true after the temperature went below 283 K. The network has `qn_reify_in`, `qn_and`, `qn_or` and `qn_not` for this.
- **Arithmetic refuses a truth value.** The law `.power == 20W * .cold` gives the error "uses pot.cold, which is a set of atoms: arithmetic needs quantities".
- **The parser reads `if` and function calls** (ADR 0014). An `if` block is a comprehension, and its condition must be known when content loads. A condition on a `bool` field gives the error "a condition is true or false, known when content loads: not bool". No file in `examples/`, in `library/` or in `tests/regress/in/` has an `if` block.
- **The functions `math.Min`, `math.Max`, `math.Clamp` and `math.Abs` exist** (`src/front/expand.c`), for numbers that are known when content loads. `math.Min(.a, .b)` in a law gives the error "math.Min: takes a number that is known when content loads". ADR 0018 section 1 makes a function call in a law an error.
- **A rate with no value stops the run.** The message is "the rate of the interaction gain has no bound: a law or a value must give it".
- **The rate kernel has a rule for a flow that the compiler cannot follow** (ADR 0024 section 2). The compiler marks the flow as watched, and the kernel then uses its older step rules for that flow.
- **Deductions in an epoch are monotonic** (ADR 0011 section 6, rule 1). No rule reads a previous value (rule 4).
- **A state has the same bits on each platform** (ADR 0004). So a propagator cannot use the functions of the C library for `exp` or `sqrt`.
- **A model cannot be a light mode today.** A map with no `evaluator` gives the error "needs two models and a map kernel". A model that an author writes in its phenomenon gives the error "unknown field 'glow'. The fields of #Model are: evaluator". A model with a named type cannot read a field of its phenomenon: "its type does not allow one of its fields".
- **The world has an existence condition in C**: `qw_exists_when`, which names a `bool` cell. Source has no form for it (`quad-ijx.7`).

## What the project owner asked for

On 2026-11-29 the owner asked this question:

> Is there a way to integrate conditionals into laws or to provide law combinators or something that would be more expressive and make for a good boundary between kernel and content?

I answered with a short form of three points and a rule for the boundary. The owner then asked for this text.

The short form was:

1. A law in an `if` block holds only while the condition is true.
2. A small set of functions: `min` and `max` first, then `sqrt`, `exp` and a power.
3. A mode that remembers is a model with a `when` on each change. Where two models have the same stocks, the compiler makes the change with no C.
4. The source states each rule of the simulated world. C has general parts that know no domain, and fast versions of laws that the source also has.

Two statements of the short form were wrong, and this text has the corrections:

- The functions have names already: `math.Min` and `math.Max`. They work only on numbers that are known when content loads.
- Point 3 is larger than the short form said. A model cannot read a field of its phenomenon. So this ADR decides only that memory stays with models (decision 3).

## What the project owner decided

On 2026-11-29 the owner accepted this ADR, with one point about decision 4:

> I accept the adr but I want to be clear that authors shouldn't need to copy laws entirely into their source to use kernels. Kernels should export entities which can be referenced in content to avoid this duplication.

Decision 4 now has this point. It agrees with two decisions of the owner in ADR 0029: "A library owns each common law. Content refers to the law and does not state it inline." and "The library type has the law and one line that names a kernel operation."

## Decision

### 1. A law in an `if` block holds while the condition is true

```cue
#Heater: #Phenomenon & {
    bus:   #PowerPort
    part:  #ThermalPort
    full:  %power
    limit: %temperature
    drawn: %power

    if .part.temperature < .limit  { on:  .drawn == .full * .bus.supply }
    if .part.temperature >= .limit { off: .drawn == 0W }

    use: #Interaction & { source: .bus.charge, sink: .part.energy, rate: .drawn }
}
```

- **The condition.** It has the forms of ADR 0022 section 1: a path to a `bool` field, a comparison, and `!`, `&&`, `||` and parentheses.
- **Which `if` block this is.** If the condition reads a field of a phenomenon, the block is a block of this ADR. If each value of the condition is known when content loads, the block is a comprehension, as it is now.
- **What the block holds.** It holds laws, and each law has a name. A field, an interaction, a port or a phenomenon in such a block is an error in this ADR. Open point 6 has the reason.
- **The cell of the condition.** The compiler makes a derived cell with the type `bool` for the condition, as ADR 0022 section 3 does for a `when`. Inspection tools show it.
- **The three results.** A condition is true, false or unknown (ADR 0022 section 2).
  - True: each law of the block holds, as each other law does.
  - False: the laws of the block do nothing.
  - Unknown: the laws of the block do nothing.
- **One direction.** The condition decides the law. The law does not decide the condition. If a law of the block cannot hold, the condition stays as it is. So the block deduces less than a full relation, and each deduction is still correct.
- **Two blocks.** Two blocks that are true give their laws together, as two laws do now. If the laws disagree, the network reports the contradiction and names the two laws.
- **No block.** If no law gives a field a value, the field is unknown. For a rate, the run stops with the message that exists. The message also names the blocks that give the rate and the values of their conditions.
- **The time.** The network decides the condition in each epoch. A stock changes at a boundary, so a block that follows a stock changes at a boundary. The world gets no new step and no new order of steps.

### 2. A law can use the functions of `math` on fields

```cue
throttle: .flow == math.Min(.setting, .from.gas / .drain)
scarce:   .pairs == math.Min(.n2, .h2)
speed:    .active == math.Exp(.barrier * (1 - .ideal / .vessel.temperature))
```

- A function call in a law is valid if the function is in the list below. This changes ADR 0018 section 1.
- With arguments that are known when content loads, a function gives a number, as it does now. With a field as an argument, it gives a propagator in the network and a derived cell (ADR 0018 section 2).
- Each propagator narrows its result. It also narrows its arguments where the result allows.
- Each function computes with whole numbers of 18 digits (ADR 0028) and rounds outward. No function calls the C library. So the result has the same bits on each platform (ADR 0004).
- The functions come in three steps. Each step is one story.

| Step | Functions | The dimensions |
|---|---|---|
| 1 | `math.Min(a, b)`, `math.Max(a, b)`, `math.Clamp(x, lowest, highest)`, `math.Abs(x)` | The arguments have one dimension, and the result has it. The kind follows the rule of a sum. |
| 2 | `math.Sqrt(x)`, `math.Pow(x, n)` | `n` is a whole number that is known when content loads. `math.Pow` multiplies the exponents of the dimension by `n`, and `math.Sqrt` divides them by 2. An odd exponent below a root is an error. |
| 3 | `math.Exp(x)`, `math.Log(x)` | The argument is a ratio, and the result is a ratio. |

- ADR 0011 section 6 names the minimum over a relation as a step that is not monotonic. `math.Min` of two cells is not that: it is a function of two ranges, and a smaller range gives a smaller result.
- The language gets no functions that an author defines. A type with laws is the form that an author uses again: `#Reaction` is one. `quad-pr0` makes that form shorter.
- `math.Sin` and `math.Cos` are not in this ADR. An orbit needs them together with a clock in source, and that is a different gap.

### 3. Memory stays with models

- A thermostat with two limits is on below 281 K and off above 285 K. Between the limits it keeps its last state. So it reads a previous value.
- No law reads a previous value (ADR 0011 section 6, rule 4). A previous value is state, and a change of state at a boundary is a transition.
- The language has that: a model, and a map with a `when` (ADR 0021, ADR 0022). This ADR adds no second construct for memory.
- `quad-50j` gets the work to make a model light enough for this use. It needs an ADR of its own. The section "What the sources say" has the three errors that such a mode gives today.
- Until then, a rule with memory is a block with one limit. Open point 2 has its cost.

### 4. The rule for the boundary between kernel and content

- **Source states each rule of the simulated world one time**, and each condition too.
- **An author does not copy a law to use a kernel.** A kernel exports its types, and content refers to them with the package name of the kernel (ADR 0029, decision 13 and section 8). The type has the law. The wall of an author is one line: `#Wall: heat.#Conduction`.
- **An author writes a law only for a rule that no kernel exports.** The blocks and the functions of this ADR are for those laws, and for the laws in the types that a kernel exports.
- **C has two kinds of code.** The first kind knows no domain: a propagator for `+`, for `math.Min` or for an `if` block, and a step method. The second kind is a kernel: a fast version of the laws in the types that it exports (ADR 0029). The tool compares that version with the laws (`--check-kernels`).
- A new rule of a simulated world that is only in C is on the wrong side. This is a rule for new work.
- The exceptions that exist now stay until their own stories:
  - `native.diffusion` and the map kernels of a room (`quad-50j`)
  - `native.conduction`, which the library of heat replaces
  - random numbers, which only a kernel can draw (ADR 0002)

## Why incremental evaluation stays valid

ADR 0011 section 6 has the rules. A block and a function follow them.

- **Each deduction in an epoch is monotonic (rule 1).** The cell of a condition starts with the two values, and a propagator can only remove one. So a block that holds in an epoch holds to the end of that epoch. A block never stops in an epoch.
- **No decision comes from an unknown result (rule 2).** `!c` is true only if `c` is false (ADR 0022 section 2). An unknown condition starts no law.
- **No result depends on an order (rule 3).** The blocks have no order, and two true blocks hold together.
- **No rule reads a previous value (rule 4).** Decision 3 keeps memory out of a block.

## What this ADR adds to the short form

1. The forms of a condition, and the rule that separates a block from a comprehension.
2. A block holds laws only.
3. The three results, and the rule that the condition decides the law and not the reverse.
4. What happens with two true blocks and with no true block.
5. The names of the functions, their three steps, and their rules for dimensions.
6. The rule that no function calls the C library.
7. The decision against functions that an author defines.
8. Point 3 of the short form becomes a decision that adds no construct, and the work goes to `quad-50j`.
9. The exceptions to the rule for the boundary.

## Acceptance tests

1. A heater with the two blocks of decision 1 uses its full power while the part is below the limit, and 0 W above it. Its power changes at the first boundary after the temperature passes the limit.
2. A block with an unknown condition starts no law. A rate that no block gives stops the run, and the message names the blocks.
3. Two true blocks whose laws disagree give a contradiction that names the two laws.
4. An `if` block whose condition is known when content loads is a comprehension. The tests of the expansion pass with no change.
5. A change of a cell that the condition and the laws of a block do not read runs no propagator of the block.
6. Each function of step 1 gives the right result for points and for ranges, and it rounds outward. Arguments with two dimensions give an error that names the two.
7. Two runs of each test world have the same state hash. Each test passes, also with the sanitizers. `tests/regress/run.sh` reports no difference, because no older content uses the new forms.
8. The four examples are the check for other domains:
   - The satellite states the shadow, the louvers and the full battery with blocks and with `math.Min` and `math.Max`.
   - The reactor uses `math.Min` for its valves and for the scarcer gas.
   - The results report the count of the laws, the count of the steps and the time, before and after. A changed expected line has its reason.

## Open points

1. **The time of a flip.** The world sees a flip at the first boundary after it. The step before used the old rate for its full length. The error is at most what one step moves. The design wants a predicted time of the crossing (section 10.2). This ADR does not add that, and I did not measure the error.
2. **A condition with one limit.** Near the limit, a heater changes its state at each step: on, then off, then on. The run does not stop, because a change needs a boundary. I did not measure the count of the steps.
3. **The gain of a flow.** In the first build, the rate of a flow can follow a law in a block or a function. The compiler then marks the flow as watched (ADR 0024 section 2). The kernel then has no gain for that flow. A later step gives the gain law the same block. I did not measure the cost.
4. **The group step** (ADR 0027). I did not check how it treats a rate from a block.
5. **The start pass** (ADR 0019). I did not check how it treats a block.
6. **A block around a thing that is not a law.** A block around an interaction or a phenomenon says that the thing exists only while the condition is true. That is the existence condition of `quad-ijx.7`, and the world has `qw_exists_when` for it. It needs its own ADR, because a cell exists for all of a run (ADR 0007).
7. **`math.Exp` and `math.Log`.** A sum of a series with a proved bound gives the same bits on each platform. The method is not designed.
8. **A kernel operation of ADR 0029.** An operation does not fit a law in a block, so the laws run. That is the present rule for a law that the operation does not know.
9. **The speed of the satellite.** The blocks remove about 20 laws. I do not know how much time that saves.
10. **The export of a kernel is not built.** ADR 0029 has the decision of the owner: a kernel carries its types, and content refers to them under the package name of the kernel. Today an author names `library/heat.quad` in each command and writes `#Conduction`. ADR 0029 open point 8 has the details that are open.

## Considered options

- **Arithmetic that acts as a switch.** The examples do this now. The section "The problem" has its costs.
- **A truth value as a number in arithmetic**, as in `.drawn == .full * .cold`. It is short. But one value then has two meanings, and a rule with two different laws does not fit a product. Rejected.
- **A function with three arguments**, such as a choice of two values by a condition. CUE has no such form, and the language follows CUE (ADR 0011). A block also takes two laws of different shapes. Rejected.
- **A kernel in C for each rule with two cases.** The rule is then not in source. Decision 4 excludes it.
- **Two models for each condition.** A condition with no memory then needs two models and two maps. A phenomenon with two conditions needs four models. Models stay for memory and for levels of detail.
- **Functions that an author defines.** A type with laws does this now, and each of its values has a path that a tool can show. Rejected.
- **The functions of the C library in a propagator.** Two platforms can give two results (ADR 0004). Rejected.
- **A block that works in each direction.** A law that cannot hold then makes its condition false. It deduces more. It also costs a test of each law of each block that is not yet decided. Deferred to a later step.

## Consequences

- ADR 0018 section 1 changes: a call of a function of `math` in a law is valid. ADR 0018 has a pointer to this ADR.
- The network gets a propagator that starts other propagators when a truth-value cell is true. It gets one propagator for each function.
- The IR gets an operation for each function, and each propagator of a block names the cell of its condition.
- `examples/satellite.quad` can lose `#Switch` for each decision with no memory. The thermostat and the radio have a limit with memory, and they keep one limit until `quad-50j`.
- A reader of a type sees each condition as a condition.
- An author must write a block for each case. The language has no `else`, because CUE has none.
- The storms of the tribe still come from a script. This ADR gives no random number, no clock, and no connection of two phenomena to each other.

## Notes from the implementation (decision 1, 2026-11-29)

The build has decision 1: a law in an `if` block. The next section has step 1 of decision 2. The export of a kernel is not built. The work list (`docs/step-method-open-problems.md`) has the measurements.

**Two statements of the accepted text were wrong, and the build shows it.**

- Open point 2 said that a condition with one limit costs steps, and that the run goes on. It does not go on in practice. A thermostat with one limit warms its part back over the limit and switches again. The rate kernel then holds the limit with steps of 4 microseconds: 230000 steps for each second of the run. The world now stops such a run with the error `QW_ECONDITION`. The message names the condition and gives the reason.
- Open point 1 said that the error of a late flip is at most what one step moves. That is true, but a step of the rate kernel can be long. In a test, the rate kernel saw a flip 600 s late. The end value was 279.96 K, and the exact value is 281.15 K. The group step (ADR 0027) reads the laws over the path of a step. So it finds the time of the flip, and it gives 281.15 K. So content with a block always has the group step. `qi_instantiate_group` selects it, and `quad run` needs no option.

**What the code has**

- **The network.** `qn_set_guard` gives the next propagators a guard: a boolean cell. A propagator with a guard runs only while the guard is true. It watches its guard. An epoch can start in part. A guard that starts again then makes the propagator run again, and each cell that it narrowed starts again.
- **The expansion.** The compiler tests two things. The condition has a reference to a field, and each field of the body is a law. Then the `if` block is a block of this ADR. Each other `if` is a comprehension, as before. This is the rule of decision 1 in a form that the expansion can test: it does not know yet which struct is a phenomenon.
- **A block in a block** gives its laws the two conditions together.
- **The condition** is an inner value of the law. Its path is the path of the law and a number, such as `orbit.dark.2`. The text form of the IR shows it: `propagator P344, in an epoch, while orbit.dark.2: orbit.sun = orbit.dark.3`.
- **The gain pass** does not follow a law of a block. A cell that only such laws compute is stuck, and a flow that follows it is watched (ADR 0024 section 2).
- **An operation of a kernel** (ADR 0029) is not in use for a law in a block. `quad ir` gives the reason: "the law gate.flow is in an `if` block".
- **The start pass** runs the laws of a block as the run does. Two true blocks whose laws disagree are an error at the load. The message names one law and shows the values.
- **No true block.** The message names the value: "pot.power has no bound at the start of the step". It says that the content has blocks. It does not name the blocks or the values of their conditions, as decision 1 asks.
- **The watch for a condition that does not settle.** `qw_block_condition` gives the world each condition. A count goes up by 4 at a change and down by 1 at a boundary with no change. Above 4000 the run stops. The count is not in a snapshot.

**The acceptance tests**

| # | Test | Result |
|---|---|---|
| 1 | The laws of a block hold while its condition is true | Passes (`test_block_run`). The flip is at the exact time. |
| 2 | An unknown condition, and a rate that no block gives | Passes in part (`test_block_guard`, `test_block_cases`). The message names the rate and not the blocks. |
| 3 | Two true blocks whose laws disagree | Passes in part (`test_block_cases`). The message names one of the two laws. |
| 4 | An `if` with a condition that is known at the load | Passes (`test_block_source`). No older test changed. |
| 5 | A change of another cell runs no propagator of the block | Passes (`test_block_guard`). |
| 6 | The functions of step 1 | Passes. The next section has the tests. |
| 7 | The same hash for two runs, the sanitizers, the regression cases | Passes: 316 tests, and 6 are new. They pass with the sanitizers and with `QN_CHECK_EPOCH` also. Of 71 regression cases, 69 have no difference. One is new, and one is the satellite. |
| 8 | The four examples | Passes. The shadow of the Earth in `examples/satellite.quad` is two blocks. The next section has the functions in the satellite and in the reactor. |

**Where a block fits, and where it does not**

- A block fits a rule whose condition nothing in the block moves: the shadow of the Earth, a valve that an operator closes, a part that fails.
- A block does not fit a rule that moves its own value back over its limit: a thermostat, a battery that stops its charge when it is full, a valve that gives no more than the tank has. Such a rule needs `math.Min`, `math.Max` or `math.Clamp` (decision 2), or two limits with memory (decision 3).

## Notes from the implementation (decision 2, step 1, 2026-11-29)

The build has `math.Min`, `math.Max`, `math.Clamp` and `math.Abs` on fields. Step 2 (a root and a power) and step 3 (`math.Exp` and `math.Log`) are not built.

**What the code has**

- **Where a call stays a call.** The place is a law, or the condition of a block. One argument reads a field. In each other place, a function gives a number when content loads, as before.
- **The values.** `math.Min` and `math.Max` take two values or more. `math.Clamp(x, lowest, highest)` is the smallest of `highest` and the largest of `x` and `lowest`. `math.Abs(x)` is the largest of `x` and `0 - x`.
- **The network.** `qn_min` and `qn_max` compute with numbers of 18 digits for each kind of cell. A fixed cell gets its bound rounded outward. Each works in each direction.
- **The IR.** A propagator has two new operations, `QI_MIN` and `QI_MAX`. The text form writes `tank.flow = min(tank.setting, tank.throttle.1)`.
- **The gain pass has no rule for these functions.** A cell that such a propagator can compute is stuck, and a flow that follows it is watched.
- **Content with such a function always has the group step**, as content with a block has. With the rate kernel, a tank behind a valve with `math.Min` went 0.02 m^3 below zero in a test: the kernel has no gain for the flow. The group step keeps the tank at zero or above.

**The acceptance tests**

- Test 6: `test_math_network` has points, ranges, each direction, the outward rounding, and the errors for two dimensions and for a set cell. `test_math_source` has the same in source. `test_math_band` has a heater with a band: the pot settles at 283.889 K, which is the exact value.
- Test 7: 319 tests pass, and 9 are for this ADR. They pass with the sanitizers and with `QN_CHECK_EPOCH` also. Of 71 regression cases, 69 have no difference. The satellite and the reactor have new lines.
- Test 8: the table has the two examples. The predators and the tribe need none of these functions: their quotients are the model.

| Example | Change | Before | After |
|---|---|---|---|
| Satellite | Four soft switches become bands with `math.Clamp` | 627 propagators, 20 s for 12 h | 304 propagators, 12 s for 12 h |
| Reactor | `math.Min` for the two valves and for the scarcer gas | 188.8 kg of ammonia in 6 h | 191.1 kg in 6 h, and the same peak of 877 K |

The satellite needed 18 s with the rate kernel, before this ADR. The results of the satellite are close: the body differs by 0.7 K at most in the run of 12 hours. The reactor makes a little more, because the smaller of two amounts is larger than their product over their sum.

