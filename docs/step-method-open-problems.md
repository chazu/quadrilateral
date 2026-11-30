# Open problems of the new step method

Date: 2026-11-27. Branch: `main`. This file is the work list. An ADR changes only after a fix ships, or after a decision not to ship one.

The proposed solution has two parts: the new step method (ADR 0027) and 18-digit parts of a law (ADR 0028). No known case gives a wrong result. The open problems are speed, missing coverage, and the fact that no independent check has attacked it yet.

## The problems

| # | Problem | Best guess for the cure | How sure | State |
|---|---|---|---|---|
| A | Three inputs with many decimals never finish | ADR 0028: the parts of a law have 18 digits. | Measured. | Done, on `main`. The three inputs end at exactly 0. |
| B | The plant is 6 times slower | Read only the laws that changed: today all laws run about 6 times for each step. Add a faster division. | Measured. | Done, on `main`. The plant with the group step now needs 12.0 s. The rate kernel needed 3.66 s before and needs 3.13 s now. The rest is in the count of the reads for each step: see the results. |
| C | Walls and other parts in C are outside the method. This costs the heater, the pipe and the plant most of their steps. | A wall reports its rate to the stepper (ADR 0009 section 9). | Built and measured. | Built on `implicit-lab` (ADR 0029, 2026-11-29): see the results. Before: Measured on 2026-11-27: the wall limits 99 % of the steps of the pipe input and 63 % of the steps of the plant. In the heater input 73 % of the steps have a trial that fails the accuracy rule, because the wall moves the stock outside the trial. |
| D | Smooth runs take about 1000 steps where the rate kernel takes about 150 | Accept it for now: the runs are more exact. A larger tolerance gives fewer steps. A method of the second order can come later. | High that it is only cost. | Parked |
| E | The input with two ponds takes 110000 steps, 10 times the expected count | Half known. The field `fill` has 9 decimals, and that makes a third of the trials fail. With the field written into the law, no trial fails, and the run still needs 98373 steps of 6 ms at its balance. The rate kernel needs 22260. The cause of the short steps is not known. | Low. | Open |
| F | Models that switch are only partly supported | Build work. No known design question. | Medium. | Open |
| G | A group of 100 stocks is slow to solve | A sparse solve. | High. Not urgent. | Parked |
| H | No independent check has attacked the new method | Decided on 2026-11-27: no hunt. Each step gets a test for regressions and for speed. | | Decided |

One smaller point needs no work now: a stock of whole pieces is at 49 or at 51 around a balance of 50 (`quad-txi`).

A worry that is gone: the experiment with finer fixed limits made the rate kernel very slow on the heater input (1603 steps became 2.3 million). With the real 18-digit parts the heater input keeps its 1603 steps. So ADR 0028 does not need ADR 0027 to go in.

## A finding on problem C (2026-11-27)

The owner said: a wall is a simulated component, and it does not belong inside a generic part of the runtime. A test showed that no change of the runtime is necessary.

`examples/thermal.quad` gives a wall its law, and then hands the moving of the heat to a kernel in C (`evaluator: "native.conduction"`). `tests/regress/in/noise/pipe.quad` has the same wall as content only: the law, and an interaction with `rate: .power`. A copy of `thermal.quad` with the wall as content, and with 12 decimals for the temperature where it has 6, gives:

| Input | Group step, before | Group step, wall as content | Rate kernel, before | Rate kernel, wall as content |
|---|---|---|---|---|
| Pipe and wall, 12 h | 50349 steps | 4181 steps | 2061362 steps | 2983 steps |
| Heater next to a wall | 18089 steps | 1931 steps | 1603 steps | 1221 steps |
| The plant, 10 h | 143191 steps, 12.0 s | 14989 steps, 1.49 s | 175494 steps, 3.13 s | 8533 steps, 0.18 s |

- The end values agree with the runs before, inside the tolerance of 1 %.
- The 12 decimals are necessary. With the wall as content and 6 decimals, the pipe input needs 858323 steps with the group step. The temperature is a derived field, and a law reads it: one quantum of the temperature is 10^10 quanta of the energy of a large room. This is the problem of ADR 0028 again, for a derived field with a kind.
- So problem C has two cures in content and one open question for the runtime: does a derived field keep the decimals of its kind, or does it have 18 digits as an inner value has?

## A direction for problem C (2026-11-28)

The owner decided the direction: a library owns each common law, a library type names the kernel operation that computes its law, and a kernel reports rates to the stepper. ADR 0029 has it, with the status "proposed". Its details wait for the owner. Nothing is built.

## The order of the work

1. Build the 18-digit parts of a law, and confirm that the stall is gone.
2. Bring the walls into the stepper.
3. Make it fast: changed laws only, and a faster division.
4. Retire the rate kernel with its five guards.

Steps 1 and 3 are done, and the owner merged them to `main` on 2026-11-27. ADR 0028 is accepted with that merge. Step 2 is built on the branch `implicit-lab` (ADR 0029 and ADR 0030, 2026-11-29). Step 4 waits.

## The checks for each step

- Each test passes, also with the sanitizers. A fresh build directory for each check.
- `tests/regress/run.sh`: 61 cases of whole runs, with the group step on and off: end values, steps, stocks below zero, and hashes.
- The run time of the plant for 10 h, with the group step on and off.

## Results

### Steps 1 and 3, 2026-11-27

The code is on `main`. The base for each comparison is commit 74e28f5.

**What was built**

- The parts of a law have 18 digits and a decimal point that follows the value (ADR 0028 sections 1 to 7). New files: `src/decimal.c`, `include/quad/decimal.h`. The network has a third kind of cell.
- One division where the cell arithmetic made two or more. The stepper counts digits with one comparison.
- An epoch runs only the laws that a changed cell can reach.
- A defect that the build found: an input or a switch that the world refused changed the state hash. It is corrected.

**Regressions**

- 301 tests pass (280 old, 21 new), also with the sanitizers.
- The speed changes alone change no result: each end value, step count and hash of the 35 cases and of the hunt inputs is the same, with the rate kernel and with the group step. 60 million random cases of the arithmetic give the same bits as the old code.
- A test build (`QN_CHECK_EPOCH`) runs each epoch in part again as a whole and compares each cell. It finds no difference in the tests, the 35 cases and the hunt inputs.
- Six tests have new expected values. Each has its reason in the test. Two of them tested a fallback for arithmetic that did not fit: that arithmetic fits now.

**What the 18-digit parts change**

| Input | Group step, before | Group step, now | Rate kernel, before | Rate kernel, now |
|---|---|---|---|---|
| `hunt5/sat18.quad` | does not end | ends at 0, never below 0, 3073 steps | ends at 5.5 × 10^-12, below 0 on the way | ends at 0, never below 0 |
| `hunt5/sat-16.quad` | does not end | ends at 0, never below 0, 2498 steps | ends at 5.4 × 10^-12, below 0 on the way | ends at 0, never below 0 |
| `hunt5/lin18.quad` | does not end | ends at 0, never below 0, 3938 steps | ends at 8.8 × 10^-11, below 0 on the way | ends at 0, never below 0 |
| Three drains (`gain/multi3.quad`) | 17922 steps | 1037 steps | 409 steps | 406 steps |
| A basin in nanolitres (`noise/dose.quad`) | 362 steps | 1268 steps | 110 steps | 112 steps |
| A slow basin (`noise/through-slow.quad`) | 460 steps | 1071 steps | 237 steps | 236 steps |

- No input has a time-out or a failure. A stock is below zero only in the four inputs whose stocks have a sign.
- With the rate kernel, 10 balances that ended a little off (for example 0.199999999) now end at the exact value (0.2).
- The two basins need 3 times the steps with the group step, as the experiment said: the step follows the curve to its end.
- 19 of the 35 cases and 13 of the 25 hunt rows do not change at all. Most of the others change by less than 5 % in their steps. Three hunt rows change more: `netscale0` needs 111 steps where it needed 74 (group step), and `q2bal` and `q2band` need 10 % and 16 % more steps with the rate kernel.

**Speed: the plant for 10 h**

| | Rate kernel | Group step |
|---|---|---|
| Before | 3.66 s | 22.2 s |
| With the speed changes only | 2.48 s | 10.1 s |
| With the speed changes and the 18-digit parts | 3.13 s | 12.0 s |

- The division gave the most: 30 % in both modes. The stepper numbers gave 12 % more for the group step.
- The epochs in part gave less than expected: 27 % fewer law runs with the group step, and 10 % with the rate kernel. In the plant most laws read a stock that moves in each step, so most laws must run again.
- The 18-digit arithmetic costs 20 % to 26 % against the fixed arithmetic.
- All 35 cases together run in half the time, in both modes.

**What limits the speed now**

A step of the group step needs about 6 reads of the laws. Two of them are large: the path check stages a range on each stock that moved, and the next read stages the points again. Each of the two runs about 85 % of the laws. The trials between them run about 35 % each. Fewer reads for each step is a change in the stepper, and it is not in steps 1 and 3.

**Open after these steps**

- ADR 0028 differed from the build in three small points. The ADR has them now.
- Two inner cells stay fixed because the rate kernel reads them: the product of a ratio and a rate, and the last sum of the net flow of a stock.
- `proto/scale/limits.patch` applies only to commits before the 18-digit parts.

### ADR 0030: the digits of a derived field, 2026-11-29

The code is on the branch `implicit-lab`. The base for each comparison is commit e4e1e7e. ADR 0030 keeps the status "proposed" until the owner accepts the build.

**What was built**

- A field with the mark `@derived` is a cell of 18 digits, with the kind of its field. A law that reads it reads each digit.
- `qw_get`, a kernel slot, the stepper and a print read whole quanta of the kind, rounded outward. The print of `quad run` does not change.
- A cell of 18 digits can have a base in the network: the range of the types of the field, such as `>=0K`. This was open point 1 of the ADR.
- A kernel that narrows takes a derived field of 18 digits. This was open point 2 of the ADR.

**Three points where the build goes further than the ADR**

- A condition on a derived field compares the 18 digits. The compiler makes a cell at `when` with the sign of the difference of the field and the number. Before, a condition was a range of whole quanta of the field. So `when: .temperature == 300.0000005K` is now a valid condition. Before, it was the error "the number is between two steps of the field". That error stays for a field with no mark.
- `qw_condition` gives the cell at `when` for such a condition, where it gave the field and a range.
- The copy of a derived field behind a port of the active model has 18 digits also.

**The pipe with the wall as content, and 6 decimals for the temperature**

| | Before | Now | With 12 decimals, before |
|---|---|---|---|
| Group step | 858323 steps | 4181 steps | 4181 steps |
| Rate kernel | 16164025 steps | 2983 steps | 2983 steps |

The end value is 290.00006 K in each run. With 6 decimals and with 12 decimals the run now has the same hash. The decimals of the kind do not change the steps. This input is the new regression case `a43-pipe-law`.

**Regressions**

- 303 tests pass (301 old, 2 new), also with the sanitizers. The test build `QN_CHECK_EPOCH` finds no difference in the tests, in the pipe with the wall as content, and in the heater input.
- Three tests of conditions have new expected values. The reason is the first point of the list above. The old expected values are now in the same tests for a field with no mark.
- 58 of the 61 regression cases do not change, in each mode. The three cases with a temperature change:

| Case | Rate kernel, before | Rate kernel, now | Group step, before | Group step, now |
|---|---|---|---|---|
| `a43-pipe-12h` (the wall in C) | 2061362 steps | 49742 steps | 50349 steps | 49694 steps |
| `lop-heater` | 1603 steps | 1435 steps | 18089 steps | 16793 steps |
| `plant-10h` | 175494 steps | 175417 steps | 143191 steps | 142857 steps |

- The end values of the three cases agree with the values before, inside the tolerance of 1 %. The largest change is in `turbine.electric` of the plant with the group step: 108352.881 became 108353.519.
- The two rooms give the same print and the same hash as before, in each mode.
- A rate can be a derived field: `outflow: %volume / %time @derived` in the tank example. It gives the same steps and the same values as a rate with no mark, in each mode.

**Speed: the plant for 10 h**

| | Rate kernel | Group step |
|---|---|---|
| Before | 3.09 s | 11.89 s |
| Now | 3.17 s | 11.75 s |

**Open after this build**

- A rate cell with no mark keeps its fixed scale (open point 3 of the ADR).
- The wall in C still limits the pipe: 49694 steps with the wall in C, and 4181 steps with the wall as content. ADR 0029 is the cure.

### ADR 0029: the heat kernel, 2026-11-29

The code is on the branch `implicit-lab`, after the build of ADR 0030. ADR 0029 keeps the status "proposed" until the owner accepts the build.

**What was built**

- **The kernel interface.** A kernel with the flag `QK_RATES` has operations (`QkOperation` in `include/quad/kernel.h`). An operation gets one table for all the things that it computes. The table has a row for each thing, and a column of ranges of 18 digits for each slot.
- **The network.** A table propagator (`qn_table`): one function for many rows. An epoch in part starts the result of a row again only if an input of that row changed.
- **The world.** `qw_operation` gives the world an operation with its rows. The world calls it at each read of the laws, also at a trial state and over the path of a step.
- **The compiler.** A type names an operation with `evaluator: "heat.conduction"`. The type keeps its law and its interaction with a rate. The compiler decides for each marked thing if the operation fits. `quad ir` shows the decision, with the reason if the laws run.
- **The kernel `heat`**, in the new directory `kernels/`, with two operations: `conduction` (the power of a wall) and `storage` (the temperature of a room from its energy). It is the library `libquadkernels.a`. `libquad.a` and the front end do not have its name.
- **The standard library** `library/heat.quad`, with the types `#HeatStore` and `#Conduction`. `examples/heat-rooms.quad` uses it: `#Room: #HeatStore` and `#Wall: #Conduction`.
- **The tool.** `quad run --laws` runs each law with no kernel. `quad run --check-kernels` runs both and compares them at each read.

**The inputs of problem C, with a marked wall**

The marked wall is `tests/regress/in/noise/thermal-heat.quad`: the wall of `examples/thermal.quad` with its law, a rate, and the mark.

| Input | Group step, wall in C | Group step, marked wall | Rate kernel, wall in C | Rate kernel, marked wall |
|---|---|---|---|---|
| Pipe and wall, 12 h | 49694 steps | 4181 steps | 49742 steps | 2983 steps |
| Heater next to a wall | 16793 steps | 1931 steps | 1435 steps | 1221 steps |
| The plant, 10 h | 142857 steps, 11.75 s | 14971 steps, 1.36 s | 175417 steps, 3.17 s | 8551 steps, 0.16 s |

These are the step counts of "wall as content" in the finding on problem C. The end values agree with the runs before, inside the tolerance of 1 %.

**The kernel and the laws**

In each input of this section, a run with the kernel and a run with `--laws` end at the same hash. They have the same count of steps. ADR 0029 asks only for agreement inside the tolerance. The runs agree bit for bit because the kernel does the arithmetic of the law in the same order.

| Input | Propagator runs, laws | Propagator runs, kernel | Time, laws | Time, kernel |
|---|---|---|---|---|
| The plant, group step | 20.1 million | 18.1 million | 1.48 s | 1.36 s |
| A ring of 100 rooms, group step | 2.64 million | 0.71 million | 0.51 s | 0.35 s |
| A ring of 1000 rooms, group step | 26.4 million | 6.7 million | 18.5 s | 16.8 s |
| A ring of 1000 rooms, rate kernel | 2.12 million | 0.57 million | 2.65 s | 2.51 s |

A ring has library rooms, library walls, and one wall of an author. The plant has few walls, so the kernel gives it 8 %.

**The acceptance tests of ADR 0029**

| # | Test | Result |
|---|---|---|
| 1 | The two rooms agree with the marks and with no marks | Passes, bit for bit (`test_heat_two_rooms`). |
| 2 | The pipe, the heater and the plant with marked walls | Passes: 4181, 1931 and 14971 steps, and the plant needs 1.36 s. |
| 3 | The runs for each step do not grow with the library walls | In part. No law of the library runs (`test_heat_mixed`). The runs still grow with the walls: see the open points. |
| 4 | A kernel with a wrong factor | Passes: the check reports it at the first read (`test_heat_check_finds_a_defect`). |
| 5 | No file of the system has the name of a kernel | In part. The system does not have the name `heat`. The older kernels (`native.conduction`, `native.rate`, the room kernels) are still in `libquad.a`. |
| 6 | A wall with a known power and no conductance | Passes: the laws compute the conductance, and `quad ir` gives the reason (`test_heat_other_direction`). |
| 7 | Each test, the sanitizers, the regression cases | Passes: 310 tests (7 new), 66 regression cases (4 new, 62 with no difference). The test build `QN_CHECK_EPOCH` finds no difference in the tests, in a ring of 100 rooms and in the plant. |

**Open after this build**

- **The fit test is strict.** A law has no direction. So a law of an author that reads the temperature of a room can give that temperature a value. The storage law of that room then runs as propagators. The result is correct, and the cost is for that room only. A test that knows the direction of a law is the cure.
- **The machinery of the rate kernel.** For each wall, the compiler makes copies of its rate and of its gains for the rate kernel (ADR 0024, ADR 0025). They are propagators, and they are what still grows with the count of the walls. They go with the rate kernel (step 4).
- **A large world.** In the ring of 1000 rooms the propagators are no longer the largest cost. The build of the world needs about 2.5 s, because it finds each path with a search. The solve of the stepper is problem G.
- **Marks that the kernels do not support yet.** A mark in a model, and a slot behind a port of an active model. The laws run, and `quad ir` gives the reason.
- **`native.conduction` is still there**, and `examples/thermal.quad` still names it. The change of the examples and of the tests to `library/heat.quad` is the next step. It changes the expected values of each test with a wall.
- **The dependencies in `quad ir`** do not list an operation.
- **The gains.** The compiler makes the gains from the law, as before. No measurement asked for a change.

### ADR 0031: a law in an `if` block, 2026-11-29

The code is on the branch `implicit-lab`. It has decision 1 of ADR 0031. The notes of the build are in the ADR.

**The time of a flip**

A pot cools at 20 W above 283 K and at 5 W below (`tests/regress/in/blocks/two-speeds.quad`). The exact value after 2 h is 281.15 K.

| Step method | End value | Steps |
|---|---|---|
| The group step | 281.15 K | 58 |
| The rate kernel | 279.96 K | 40 |

The rate kernel sees the flip after its step, 600 s late. The group step reads the laws over the path of a step. A path that crosses the limit has no value for the rate, so the step ends at the limit. Content with a block now always has the group step.

**A condition that does not settle**

A heater with one limit, in a pot that loses heat to cold air. At the limit the heater switches at each step.

- The rate kernel holds the limit with steps of 4 microseconds: 212000 steps for the first 5 s after the limit.
- The group step did not pass the limit in 60 s of computer time.
- With the watch of the world, the run stops in 0.14 s with a message.

**The satellite, one orbit, with the shadow as two blocks**

| | Steps | Propagator runs | Time |
|---|---|---|---|
| The old law of the shadow, rate kernel | 31472 | | 2.6 s |
| The old law of the shadow, group step | 8634 | 52.9 million | 3.3 s |
| Two blocks, group step | 6949 | 41.7 million | 2.6 s |

The blocks replace three laws. The wing is 3.7 K colder at its lowest point (182.9 K, before 186.6 K), because the edge of the shadow is now sharp. The body differs by 0.08 K at most. Twelve hours need 20 s. Before, they needed 18 s with the rate kernel.

**Not measured**

- The cost of flows without a gain. A flow that follows a law of a block is watched.
- A block in a model, and a block with a law that reads through a port of an active model.

### ADR 0031: the functions of `math` on fields, 2026-11-29

The code has `math.Min`, `math.Max`, `math.Clamp` and `math.Abs` on fields. The notes of the build are in the ADR.

**A valve with `math.Min`**

A tank of 1 m^3 behind a valve. The valve gives 0.001 m^3/s, and no more than 1/100 of the water in each second.

| Step method | The lowest value of the water |
|---|---|
| The group step | 0 m^3 or above |
| The rate kernel | -0.0207 m^3 |

The rate kernel has no gain for the flow, because the gain pass has no rule for the smallest of two values. Content with such a function now always has the group step.

**A heater with a band**

The heater of the section before, with `math.Clamp` between 281 K and 285 K in the place of one limit. The pot settles at 283.888888 K with the group step. The exact value is 283.888... K. With the rate kernel it moves between 283.84 K and 283.91 K.

**The satellite and the reactor**

| | Propagators | Steps | Propagator runs | Time |
|---|---|---|---|---|
| The satellite, one orbit, soft switches | 627 | 6949 | 41.7 million | 2.6 s |
| The satellite, one orbit, bands | 304 | 6861 | 23.0 million | 1.5 s |
| The satellite, 12 h, soft switches | 627 | | | 20 s |
| The satellite, 12 h, bands | 304 | | | 12 s |

The reactor with `math.Min` needs 16526 steps for 6 h. Before, it needed 12157 steps with the rate kernel and 18715 with the group step. The run needs 0.07 s.

### ADR 0029, decision 13: a kernel exports its types, 2026-11-30

The kernel `heat` carries its library, and the compiler loads it with the kernel. The library is `kernels/heat.quad`, and the directory `library/` is gone. Content refers to `heat.#HeatStore` and names no file. ADR 0029 has the notes.

The 71 regression cases have no difference: the same end values, the same counts of steps and the same hashes. The compiler now loads the library of the kernel for each case, also for a case that does not use it.

