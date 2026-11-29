---
status: proposed
---

# The system sets the digits of a derived field

## The problem

A derived field is a field that the laws compute from the state (ADR 0019). The temperature of a room is one. Its cell has the scale of its kind, and `examples/thermal.quad` has `%temperature: { scale: -6 }`.

So the author of the kind sets the decimals of a value that the system computes. A wrong choice costs steps, and the author has no way to know the right one. The work list (`docs/step-method-open-problems.md`) has the measurement: with the wall as content and the group step, the pipe input needs 858323 steps with 6 decimals and 4181 steps with 12. One quantum of the temperature is 10^10 quanta of the energy of a large room.

This is the problem of ADR 0028 again. ADR 0028 solved it for the inner values of a law, and it left a field as it was.

## What the sources say

- The design document has three levels of control for an author (section 11.5). A tolerance is at the middle level. The decimals of a computed value are at no level.
- ADR 0028 section 1: "A field does not change. A field with a kind has the scale of its kind." Its open points say: "A derived field with no kind can float in a later step."
- ADR 0019 section 4: a derived field is a derived cell. The laws give its value, the state hash does not cover it, and the world refuses an input to it.
- `include/quad/network.h` has the floating cell of ADR 0028: an interval of numbers of 18 digits. `qn_get` gives its value "rounded outward to the scale of its type".

## What the project owner agreed to

On 2026-11-29 the owner agreed to this short form:

> A computed field gets 18 digits from the system, as the parts of a law have now. The decimals of a kind are then for stored values and for print.

The owner also agreed that this is an ADR of its own and that it is not measured.

## Decision

1. A field with the mark `@derived` becomes a floating cell (ADR 0028), with or without a kind.
2. The scale of its kind stays in its type. A print, a kernel slot and each other reader of whole quanta get the value rounded outward to that scale, as `qn_get` gives it today.
3. A law that reads the field reads all 18 digits.
4. A field with no mark does not change. A stock, a parameter and an input keep the scale of their kind.
5. The start value of a derived field does not change (ADR 0019 sections 2 and 3). The compiler computes the stock from it.

## What this ADR adds to the short form

1. The rule is for a field with the mark `@derived`, and for no other field (points 1 and 4).
2. A reader of whole quanta gets the rounded value (point 2).

## Acceptance tests

1. The pipe input runs with the wall as content and `scale: -6` for the temperature. It needs about the steps that it needs with 12 decimals today (4181), and not 858323.
2. `quad run` prints a temperature with the decimals of its kind, as today.
3. The two-room world has the same state hash as before. A derived cell is not in the hash.
4. Each test passes, also with the sanitizers, and `tests/regress/run.sh` passes. A changed step count has its reason in the results.

## Open points

1. **A bound from a type.** `temperature: %temperature & >=0K` gives a derived cell a base range today (ADR 0019 section 4). A floating cell has no base value. The build must keep the bound.
2. **A kernel that narrows.** ADR 0019 lets such a kernel narrow a derived field. A custom propagator does not take a floating cell today.
3. **The rate cell.** A rate cell is a field with a fixed scale (ADR 0020). ADR 0028 names it as a later step. This ADR does not change it.
4. **The cost.** The 18-digit arithmetic costs 20 % to 26 % against the fixed arithmetic for an inner value (work list). The cost for derived fields is not measured.

## Considered options

- **The author gives the kind more decimals.** This works today, and the work list used it. The author must know a number that depends on the sizes of other things in the world.
- **The compiler picks a fixed scale from the sizes of the stocks.** ADR 0018 tried fixed rules for inner values, and two of them failed.
- **A floating cell (chosen).** The mechanism exists, and no author sets a number.

## Consequences

- The decimals of a kind no longer change the count of steps for a derived field. They change what a print shows and what a kernel slot reads.
- Each law that reads a derived field computes with 18 digits. Until now such a law used fixed arithmetic if all its cells were fields.
- Step counts and end values of existing inputs can change inside their tolerance.
