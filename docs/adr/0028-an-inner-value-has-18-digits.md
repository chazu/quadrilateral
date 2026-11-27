---
status: accepted
---

# An inner value of a law is a number of 18 digits, and its scale follows the value

## The problem

A law is computed in parts. In `.outflow == .most * .volume / (.volume + .half)` the product and the sum are **inner values**: cells that the compiler makes, with no field in the content (ADR 0018 section 2).

A cell holds whole quanta of a fixed scale in 64 bits. That is about 18 digits. More decimals leave less room for large values. So ADR 0018 section 3 gave each inner value a fixed scale with limits:

- An inner product has at most 12 decimals.
- An inner quotient has at least 6 decimals more than the default of its dimension, and at most 12.

These limits are too coarse for a small value. `tests/data/boundary/hunt5/sat18.quad` shows it. The volume has 18 decimals, `most` is 0.01 m^3/s, and `half` is 0.001 m^3. At a volume of one quantum (10^-18 m^3):

| | Exact | With 12 decimals (today) |
|---|---|---|
| `most * volume` | 10^-20 m^6/s | 0 .. 10^-12 m^6/s |
| The outflow that the law gives | 10^-17 m^3/s | 0 .. 10^-9 m^3/s |

`quad run` prints the second column. The range of the outflow is 10^8 times the value. A kernel or a stepper moves the middle of a range. The middle is 5 × 10^-10 m^3/s, and in one tick of a microsecond it moves 500 quanta of the stock.

Two defects follow from this one range:

- **The rate kernel passes zero.** The stock goes to -1.6 × 10^-11 m^3 and rests at 5 × 10^-12 m^3 (`quad-nlg`, `quad-xn3`).
- **The group step of ADR 0027 stalls.** The stock moves between 1 quantum and -499 quanta, with one tick for each move, and the run does not end.

A coarse quotient costs steps. In `tests/data/boundary/gain/multi3.quad` the quotient `volume / empties` has 9 decimals, and the rate cell has 15. The rate then changes in jumps of a million of its quanta. The group step needs 17922 steps for a run that needs about 1000.

## What the sources say

ADR 0018 names the limit of its own rule, in its consequences:

> A fixed scale cannot serve every magnitude. A scale that follows the value is the full answer, and it is `quad-qx3`.

The ticket `quad-qx3` is from the review of ADR 0018 on 2026-11-22:

> A derived cell is not state, so it can have another domain: an interval with a decimal exponent that follows the value, with integer arithmetic and outward rounding (deterministic, sound). ADR 0012 added set cells as a second domain in the same way.

ADR 0018 also records two rules that failed. The exact scale gave a product of six factors 31 decimals, and no value fits there. The default scale of the dimension made a small value round to nothing.

ADR 0001 has state as fixed point, and it has each bound of a range rounded outward: "A result always contains every exact answer." ADR 0004 has the same inputs give the same state, bit for bit. ADR 0018 section 2 has an inner value as a derived cell: it is not state, the state hash does not cover it, and it takes no input.

The stepper of ADR 0027 section 5 already uses "numbers with a whole-number mantissa and an exponent, with a fixed rounding".

The design document and the original conversation have no rule for the scale of an inner value. The conversation says only: "I'd start with integer intervals" (line 1398).

## What the project owner agreed to

On 2026-11-27 the report on the prototype of ADR 0027 named the scales of the inner values as the cause of its stall. It recommended a change in the compiler, in an ADR of its own: the parts of a law get enough decimals. The owner answered "write the adr".

So the short form is: **the parts of a law get enough decimals.** How they get them is the proposal of this ADR. The section "What this ADR adds to the short form" lists each detail.

## Decision

### 1. An inner value floats

- The value of an inner operation of a law is a **floating cell**: a cell whose two bounds are numbers of 18 digits, each with its own decimal exponent. The operations are the sum, the difference, the product and the quotient.
- The same holds for the inner values of a law that the compiler makes: the laws of a gain (ADR 0024, ADR 0025) and of the size rule (ADR 0026).
- A number in a law does not change. It is a point with the scale that makes it exact (ADR 0018 section 3).
- A field does not change. A field with a kind has the scale of its kind. A field with a dimension and no kind has the default scale (ADR 0018 section 4), or the scale of a rate (ADR 0020).
- The result cell of a gain does not change in this ADR. A kernel and the stepper read it, and it keeps its fixed scale (ADR 0025).
- Two inner values stay fixed for the same reason, because the rate kernel reads them: the product of a ratio and a rate, and the last sum of the net flow of a stock.
- The checks of dimensions and kinds in the front end do not change. An inner sum or difference still has the kind of its operands for those checks.

### 2. The form of the number

- A bound is `m × 10^e`. `m` is a whole number of exactly 18 digits, and `e` is a whole number. Zero is `m = 0`. So one value has one form.
- A cell can have no bound on a side, as today.
- The two bounds of one cell have two exponents. A range from 10^-20 to 1 then keeps its lower bound. With one exponent for the cell the lower bound is 0, and a division by that range has no bound.
- The exponent has a fixed range of 16 bits. A bound that is too small rounds outward within that range. A bound that is too large becomes no bound on the outward side, and the largest number on the inward side. Each result stays sound.
- This is the number form of the stepper of ADR 0027 (`QgNum` in `src/group.h`). A cell has its own type for it (`QDec` in `include/quad/decimal.h`), because a cell rounds outward and the stepper rounds toward zero.

### 3. The arithmetic

- A propagator computes the exact result in whole numbers of 128 bits. The product of two numbers of 18 digits has 36 digits, and 128 bits hold 38.
- It then rounds each bound outward to 18 digits: the lower bound down, and the upper bound up. The result contains each exact answer (ADR 0001).
- The rounding of one operation is less than one unit of the 18th digit. That is a part of 10^-17 of the value, at each size of the value.
- A sum of a large value and a small value loses digits of the small value. The result is wider, and it is sound.
- A division by a range that contains zero has no bound, as today.
- A cell narrows by the meet of its value and a new value. The meet takes the larger lower bound and the smaller upper bound. It does not round, so a cell never gets wider in an epoch.
- Each step is arithmetic of whole numbers. No floating point of the machine has a part. The same inputs give the same values on each platform (ADR 0004).

### 4. The border with a cell of a fixed scale

- A propagator that reads a field and gives an inner value takes the field as a number of 18 digits. A value of 19 digits rounds outward by one digit.
- A propagator that reads an inner value and gives a field rounds outward to the scale of the field. The rounding is less than one quantum of the field. ADR 0018 section 3 has the same rule today.
- So a law loses digits at one place: where its result goes into a field.

### 5. Inequalities and conditions

- `a <= b` lowers the upper bound of `a` and raises the lower bound of `b`, as in ADR 0018 section 5.
- `a < b` removes one quantum from a fixed cell. From a floating cell it removes one unit of the 18th digit of the bound.
- A condition of ADR 0022 on a floating cell compares the sign of a difference with 0, exactly. The form "cell op number" makes one more inner value for that difference.

### 6. What does not change

- State is fixed point. A stock holds whole quanta, and a transfer moves whole quanta (ADR 0001). A floating cell never holds state.
- A floating cell is a derived cell: it is not in the state hash, it takes no input, and a snapshot does not store it (ADR 0018 section 2). The form of a snapshot and the rule of the hash stay.
- An inner value keeps its path, such as `tank.speed.1`.

### 7. What this replaces

- The limits of ADR 0018 section 3: 12 decimals for a product, and the 6 decimals and the 12 decimals for a quotient.
- The consequence of ADR 0018 that an author gives a very large or a very small inner value a field with a kind.
- The ticket `quad-qx3`.

## What this ADR adds to the short form

The short form is "the parts of a law get enough decimals". Each point below is more than that, and each is a proposal.

- A scale that follows the value, and no finer fixed limit (section 1).
- Each inner operation floats, the sum and the difference also (section 1).
- The inner values of the gain laws and of the size rule float. The result cell of a gain does not (section 1).
- 18 digits, and exactly 18 for a value that is not zero (section 2).
- One exponent for each bound, and what happens outside the range of the exponent (section 2).
- The same number form as the stepper of ADR 0027 (section 2).
- Outward rounding to 18 digits after an exact result in 128 bits (section 3).
- The meet does not round (section 3).
- The rules at the border with a field (section 4).
- `a < b` removes one unit of the 18th digit of a floating cell (section 5).
- The network gets a third kind of cell, after the range of quanta and the set of ADR 0012 (consequences).
- The acceptance tests and their numbers.

## Evidence

No code has a floating cell yet. The evidence is an experiment with finer fixed limits. It shows what more decimals do, and what a fixed limit cannot do.

`proto/scale/limits.patch` makes the three limits of `inner_scale` (`src/front/elab.c`) values from the environment. The runs below use branch `implicit-lab` (a65d4c6) with that patch, and a checker that reads each change of a stock. "18 decimals" is a limit of 18 decimals for a product and for a quotient. Each run has a tolerance of 1 %.

### The law at one quantum

`sat18.quad` with a volume of one quantum at the start. The exact outflow is 10^-17 m^3/s, which is 10 quanta of the rate cell.

| Limit | The outflow that the law gives | The volume after 1 s (rate kernel) |
|---|---|---|
| 12 decimals | 0 .. 10^-9 m^3/s | -3.6 × 10^-12 m^3 |
| 18 decimals | 0 .. 10^-15 m^3/s | 0 |

With 18 decimals the range is still 100 times the value. More decimals leave less room: with the exact 21 decimals, the product at the start (0.01 m^6/s) does not fit. A number of 18 digits gives the product as exactly 10^-20, and the outflow within one quantum of the rate cell.

### The inputs that stall

Three inputs with a leak to zero and no floor in the content, for 300 s with one stop. The table has the end value and the lowest value of the volume.

| Input | Rate kernel, 12 decimals | Rate kernel, 18 decimals | Group step, 12 decimals | Group step, 18 decimals |
|---|---|---|---|---|
| `hunt5/sat18.quad` | ends at 5.5 × 10^-12, lowest -1.6 × 10^-11 | ends at 0, never below 0 | does not end | ends at 0, never below 0, 3087 steps |
| `hunt5/sat-16.quad` | ends at 5.4 × 10^-12, lowest -1.6 × 10^-11 | ends at 0, never below 0 | does not end | ends at 0, never below 0, 2498 steps |
| `hunt5/lin18.quad` | ends at 8.8 × 10^-11, lowest -7.0 × 10^-11 | ends at 0, lowest -5.2 × 10^-17 | does not end | ends at 0, never below 0, 3847 steps |

The runs with a stop each 10 s give the same picture. The other 19 runs of the hunt list give the same end values with both limits. One of them needs 111 steps where it needed 74, and the others change by at most 3 %.

### Steps

The 35 cases of the earlier checks, with the group step. "Finer" is 18 decimals as the limit, and a quotient with 9 decimals more than the default of its dimension.

| Input | Steps today | Steps with finer inner values |
|---|---|---|
| Three drains through ports (`gain/multi3.quad`) | 17922 | 1037 |
| A basin in nanolitres (`noise/dose.quad`) | 362 | 1160 |
| A slow basin (`noise/through-slow.quad`) | 460 | 1064 |
| A heater next to a wall (`noise/thermowall-20000.quad`) | 18089 | 18361 |
| The plant, 10 h | 143180 | 143286 |
| Two ponds and a pump (`stock/cascade2.quad`, not in the 35) | 111582 | 110634 |

- The input with three drains needs 17 times fewer steps. The coarse quotient was the cause.
- Two smooth inputs need about 3 times the steps, and the basin in nanolitres shows the reason. At 10000 s the exact curve is 2.27 × 10^-8 m^3 below the balance. The run of today is at the balance, after 362 steps. The finer run is 2.40 × 10^-8 m^3 below it, after 1061 steps. So the run of today leaves the curve early, and the finer run follows it. The slow basin probably has the same reason. The other smooth inputs of the list need about 1000 steps with both limits.
- The heater, the plant and the ponds do not change. The heater and the plant have a kernel in C next to the group, and ADR 0027 names that as their cost. The cause for the ponds is not known.
- One case does not run with the finer limits: see the next section. Each of the other cases keeps its step count within 5 %. No case has a stock below zero that did not have one before.

### What a finer fixed limit breaks

- **Range.** `gain/quadleak.quad` has a leak of V² and a balance at 10 m^3. With 18 decimals the product holds at most 9.2 m^6, and the run stops with "the laws have no state". With 12 decimals it runs.
- **Tests.** Three of the 280 tests fail with 18 decimals. One is the law of radiated power of ADR 0018 (`test_elab_expressions`).
- **A quotient with 18 decimals.** Five of 10 inputs do not start: a rate of 10 m^3/s does not fit.

So each fixed limit trades the small values for the large values. That is the reason for a scale that follows the value.

### Where the time goes

A profile of the plant run for 10 h (2 s of samples, branch `implicit-lab`, fixed scales as today):

| Part | Rate kernel | Group step |
|---|---|---|
| Arithmetic of the cells (multiply, divide, convert, round) | 74 % | 63 % |
| Of that, the division of 128 bits in the library of the compiler | 29 % | 26 % |
| The arithmetic of the stepper's numbers of 18 digits | none | 18 % |
| The bookkeeping of the network | 20 % | 17 % |

So the arithmetic decides the speed of a run today, and most of it is the division by a power of ten after each operation. A floating cell has the same kind of work: an exact result, and a division by a power of ten. The routine for the stepper's numbers takes 18 % of the run, and nobody wrote it for speed.

### The rate kernel and finer values

With the rate kernel and the finer quotient, the heater input needs 2279297 steps. Today it needs 1603. The group step needs 18361 with both limits.

The run did not find the cause. The input has a stiff loop at a balance, as `quad-a43` has, where the rate kernel is known to take short steps. The coarse quotient probably hid small changes from the guards of the kernel.

The build with the real floating cells does not show this effect: see "The build".

## The build

The owner asked for the build on 2026-11-27, and merged it to `main` on the same day. The work list `docs/step-method-open-problems.md` has the full results.

- The code: `src/decimal.c`, `include/quad/decimal.h`, a third domain in `src/network.c`, and the elaborator. The limits of ADR 0018 section 3 are gone.
- 301 tests pass, also with the sanitizers. 21 are new, and six old tests have new expected values, each with its reason in the test.
- The three inputs that stalled end at exactly 0 and never go below 0, with the group step and with the rate kernel.
- `gain/multi3.quad` needs 1037 steps with the group step, where it needed 17922.
- With the rate kernel, 10 balances that ended a little off now end at the exact value.
- The basin in nanolitres and the slow basin need 3 times the steps with the group step (1268 and 1071), as the experiment said.
- The heater input keeps its 1603 steps with the rate kernel. The 2.3 million steps of the experiment with finer fixed limits do not come back. So this ADR does not need ADR 0027.
- The cost: the plant for 10 h needs 3.13 s with the rate kernel and 12.0 s with the group step. With the same code and fixed arithmetic it needs 2.48 s and 10.1 s. So the floating arithmetic costs 20 % to 26 %.
- The acceptance tests 1 to 9 hold. Test 7 ran on one platform.

## Acceptance tests

1. `sat18.quad` at a volume of one quantum: the law gives an outflow within one quantum of the rate cell of 10^-17 m^3/s.
2. `sat18.quad`, `sat-16.quad` and `lin18.quad` end at exactly 0 with the group step and no floor. No value is below 0. This holds for one stop and for a stop each 10 s.
3. The law of radiated power `sigma * area * T * T * T * T` gives its power, with a range that is not wider than today.
4. `gain/quadleak.quad` runs to its balance at 10 m^3.
5. The product of the Planck constant and a frequency has no field for the inner value. Its range is at most 10^-16 of its value.
6. `gain/multi3.quad` with the group step needs at most 1200 steps.
7. Two runs with the same inputs give the same hash, on two platforms. A snapshot gives the same run.
8. Each of the 280 tests passes. A test with an exact number can get a new number, and the change of each number has a reason in the commit.
9. The plant runs in at most 1.5 times the time of today, with the same step method. This number is a proposal.

## The state of the proof

Shown, with finer fixed limits:

- The limit of 12 decimals is the cause of the stall of the group step. It is also the reason that the rate kernel rests off zero.
- Finer inner values end the stall in each of the three inputs.
- A coarse inner quotient is the cause of the 17922 steps of the input with three drains.
- No fixed limit serves each content: 18 decimals break an input, three tests, and the range of a quotient.

Shown by the build:

- The floating cell works in the network, with its border to a field, in each direction of a propagator.
- Its cost is 20 % to 26 % of the run time of the plant.
- The rate kernel does not get slower on the heater input.

Not shown:

- **The step counts of the heater, the plant and the ponds.** The 18-digit parts do not change them.
- **Two platforms.** The hash of a run is tested on one platform.

## Open points

- **The order of the work.** The group step of ADR 0027 needs this ADR to end its stall. This ADR does not need the group step: the build shows no loss for the rate kernel.
- **A rate with no more decimals than its stock.** A rate cell has the scale of its stock with 6 more decimals, and at most 18 (ADR 0020). For a stock with 18 decimals the rate has the decimals of the stock. `lin18.quad` with the rate kernel still passes zero by 5 × 10^-17 m^3. A rate cell is a field, so this ADR does not change it. A derived field with no kind can float in a later step.
- **The result cell of a gain.** It has a fixed scale from the sizes of two stocks (ADR 0025). The stepper turns it into a number of 18 digits. A gain that floats is the next step, and it is not in this ADR.
- **The relative form of the gain pass.** ADR 0025 computes each gain in a relative form with a size for each stock, so that the fixed scales of the inner values fit. With floating inner values that form is not necessary. This ADR does not remove it.
- **A field with a coarse kind.** In `stock/cascade2.quad` the content gives `fill` the kind `%ratio` with 9 decimals, and a law multiplies it by 10000 m^3/s. That is the choice of the author, and this ADR does not change it. `quad check` can warn about a field that is much coarser than the cells that read it. That is a ticket of its own.
- **The cause of the steps of the ponds.** 110000 steps for a damped swing of 95 turns is 10 times what ADR 0027 expects. The cause is not known.
- **The range of the exponent and the size of a cell.** A cell of today has 16 bytes. Two exponents need more. The build decides the layout.
- **More than 18 digits.** A mantissa of 128 bits has 38 digits, and its products need 256 bits. 18 digits are the digits of each field, so a law does not lose more than its fields have.

## Considered options

- **Finer fixed limits.** The experiment did this. It ends the stall, and it breaks the range of other content. We rejected it as the answer.
- **The compiler gives each inner value the scale that its law needs.** For `sat18.quad` the exact scale of the product is 21 decimals. A cell then holds at most 0.0092 m^6/s, and the product at the start is 0.01. The compiler does not know the sizes of the values, so it cannot choose a scale that fits. We rejected it.
- **Inner values of 128 bits.** ADR 0001 reserves that width. It moves the limit from 18 digits to 38, and a product of three values needs 256 bits. The limit stays, and the Planck constant is still outside it. We rejected it.
- **One propagator for a whole law, with exact arithmetic inside.** The result of the law is then exact. The inner cells stay coarse for a message, for a gain, and for the other directions of the law. It is a second way to compute the same law. We rejected it.
- **The floating point of the machine (binary, 64 bits).** It is the fastest form: the section "Where the time goes" shows that arithmetic is three quarters of a run. We rejected it for three reasons.
  - A binary number cannot hold 0.01 or 0.1 exactly. With outward rounding, each value that the content states becomes a small range, and an exact result becomes a range of 3 quanta in its field. The report of 2026-11-26 names a range that is only rounding as a cause of the defects of the rate kernel. A decimal number keeps a stated value as a point.
  - It has 15 to 16 digits, and a field has 18. A law on large values then loses up to 3 digits of its fields.
  - The four basic operations give the same bits on each modern platform, but only if the compiler does not join or reorder them. That depends on the flags of each build, and a breach is silent: two machines get two hashes. An inner value decides a rate, and a rate decides state (ADR 0004).
- **Exact fractions.** The numbers grow with each operation, with no bound. We rejected it.
- **The author names each inner value.** This is the way out of today. Each author then has to know the limits of the compiler. We rejected it as the answer.
- **One exponent for a cell.** It is smaller. A small lower bound next to a large upper bound becomes 0, and a division by that range has no bound. We rejected it.

## Consequences

- The result of each content with an inner product or quotient can change in its last digits. Tests with exact numbers get new numbers. The hash of a run changes, and the rule of the hash does not.
- A law sees small values. A stock near zero then gets a rate near zero, where today it gets a range around zero.
- A stepper follows a curve down to its last decimals. Some smooth runs need about 3 times the steps, and they are more exact near their balance.
- The network gets a third kind of cell. The world gets a call for a derived floating cell. The IR prints an inner value with its dimension and "18 digits", where it prints a scale today.
- ADR 0018 section 3 and its consequence on large and small inner values change with this ADR.
- `quad-qx3` closes with the build. The causes of `quad-nlg` and `quad-xn3` go with it.
- An author does not need a field with a kind for an inner value of a law.
