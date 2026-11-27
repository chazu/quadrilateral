# A lab for an implicit step of a group of stocks

Status: a throwaway prototype in Python, on branch `implicit-lab`. It is not a part of the runtime.

## The question

The rate kernel holds each rate for a step. Five guards keep that step short enough, and each guard failed at its edges on 2026-11-26 (`docs/reports/2026-11-26-step-control-of-the-rate-kernel.md`).

The lab tests another way. The step uses the flow at its end. The gains of the compiler help to find the state at the end. A step that is too long is then less exact, and it cannot make a stock leave its balance.

The lab answers three questions:

1. Does this way hold the properties with no rule for a special case?
2. Does it work in whole numbers, with stocks in quanta and rates in cells?
3. What does it cost?

## What the lab models

- A stock is a whole number of quanta. A flow moves whole quanta and keeps a carry.
- A rate is a cell with a scale. A law gives a range, and the stepper moves the middle.
- A gain has 9 digits. A gain can be missing or wrong.
- Time is a whole number of ticks of one microsecond.
- One stepper moves all stocks of the model as one group. ADR 0009 section 9 plans this mode for the host.

The lab does not model: kernels, ports, models and switches, reactions with ratios, a kernel in C, or the network of propagators. The models of the inputs are written by hand from the `.quad` files, with the gains as formulas.

## The step

For a step of length h, the state at the end is V1 with `V1 = V0 + h × f(V1)`, where f is the net flow from the laws.

1. **A trial.** The stepper solves for V1 with the gains, reads the laws at that state, and repeats.
2. **The laws decide.** A trial holds only if the laws at the end state agree with it. A gain is used below one quantum of a stock only after the laws confirmed it in the same trial.
3. **The accuracy rule.** The net flow of a stock changes by at most the tolerance from one step to the next. The tolerance is 1 % in each run here.
4. **No rollback.** If a trial does not hold, the stepper halves the step and tries again. Nothing is committed before a trial holds.
5. **The limiter.** A stock with a floor gives at most what it has. Its outflows get smaller, each by the same part.

The arithmetic of the solve keeps 62 bits for each number, as a number with a mantissa and an exponent in C would. The result does not depend on that precision, because the laws check each trial.

## How to run

    python3 cases.py            # the worst inputs of 2026-11-26, about 15 s
    python3 cases.py mm50 pipe  # single cases
    python3 props.py 25 1       # random content: 25 runs for each property, seed 1

## Files

- `lab.py`: the stepper.
- `cases.py`: 20 cases from the inputs of the hunts, with their properties.
- `props.py`: the properties with random content.
- `RESULTS.md`: what the lab showed.
