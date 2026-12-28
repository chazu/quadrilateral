# Deriving execution guarantees from laws

The [scalar residue proof](PRECISION.md) certifies `gated`, tightens two bounds and tests a cache overflow.
This report isolates the coefficient and parity tests. See [wrapping words](../../docs/observations.md#wrapping-words) for the production compiler and runtime.

The [moving-observer experiment](MOVING.md) started with a known stencil and a hand proof of bounded history. Here the input is an inherited equality on a typed structure. The research pass in [infer.c](infer.c) derives a conservative dependency set, a sufficient replay depth when possible and, separately, an update for the total when it can prove one. [moving.c](moving.c) consumes the first two. The total is checked against a full run. The [production word plan](../../include/quad/word.h) exposes the normalized polynomial and the retained source equality.

## Run it

From the repository root, run `make infer` for all examples and the generated family. `make test` includes these checks. To inspect a single instance, try `make infer LAW=ring`, `make infer LAW=gated` or `make infer LAW=ambiguous`. The last command deliberately exits with failure. For a separate file, save the following as `custom.quad` and run `make infer LAW_FILE=custom.quad LAW=myStep`.

```text
#Tap: {offset: %count, value: %count}
#Word32: {next: %count, drive: %count}
#Custom: #Word32 & {
    input: #Tap & {offset: -2}
    step: .next == 16 * .input.value + .drive
}
myStep: #Custom
```

The previous site is two places to the left. Each tick gains four bits of agreement. Eight retained commands suffice. The total advances by sixteen times its old value plus the sum of the driving inputs.

## What the declaration supplies

The opt-in profile defines synchronous updates on a periodic ring, with unsigned words and arithmetic modulo 2³². The host supplies an external word per site from the command (a,b), using uᵢ = a(i+1)+b. A direct #Tap child of #Word32 reads its value from the preceding tick at the given relative offset. The next field is the output. These timing, topology and arithmetic choices are premises. A general relational equality has no privileged direction of time. The %count fields carry structure and integer parameters through the existing front end. This experiment does not change their ordinary arithmetic semantics in Quad.

The front end loads and unifies the source. The pass reads inherited arithmetic records with qf_records, follows the record prefix and tag paths, and identifies roles by resolved node identity. Two paths to one input denote the same variable. Distinct roles sharing a node are refused. A fixed parameter can arrive through inheritance. An unbound value cannot silently become a constant.

The pass subtracts the two sides of one equality, expands integer sums, differences and products, combines like monomials, and isolates next when it occurs with coefficient +1 or −1 and nowhere else after simplification. Reversing or redistributing the original equation yields the same optimized kernel. Only exact polynomial identity enables that specialization. Other accepted laws run through the polynomial evaluator.

The prototype takes text files under 8 KiB, five possible offsets from −2 to +2, at most 64 intermediate terms, exponent 15 per variable and expression depth 48. It refuses unresolved offsets, conflicting roles, unsupported operators and over-budget expressions. The [fixtures](laws.quad) contain nine rejection tests. In particular, 2y = 2x permits y = 0 and y = 2³¹ for x = 0. In contrast, y = 2yx has only y = 0 because 1−2x is odd, yet the pass refuses that implicit equation too. Rejection is a limit of this compiler fragment, not a verdict on satisfiability.

## Independent conclusions

**Local dependence.** `reads` records the state taps in the relation. `deps` records those remaining after polynomial normalization. Equal terms cancel, even across feature aliases. This is an upper bound. For example 2³¹x(x−1) is identically zero on words since two consecutive integers have even product. The pass still retains x and certifies two ticks where one suffices. The planner translates a single surviving tap exactly at each depth. With multiple taps it merges symmetric intervals using the largest absolute offset. Gaps such as those in {−2,+2} can cause extra work.

**Aggregate evolution.** Sum the update over a periodic ring. State monomials that differ only by shifting every index have the same sum. Align the leftmost factors and add their coefficients. If every nonlinear class cancels and drive occurs only linearly on its own, the remaining coefficients give

    S' = A S + B sum(uᵢ) + C N  (mod 2³²).

For g xᵢ(1+xᵢ₋₁−xᵢ₊₁)+uᵢ, adjacent products cancel, so A=g, B=1, C=0. With g=1 the total evolves exactly even though distinct uniform seeds survive forever under zero input. Conversely, 2xᵢ+4xᵢ₋₁xᵢ₊₁+uᵢ forgets but its total needs additional information. Two unit impulses at distance two versus three on a sufficiently long ring give equal starting totals and different next totals. `sum=unknown` only says the linear summary test failed.

**Recovery.** A bound h means that *every* pair of initial rings subjected to the same h commands reaches identical full state. Replaying those commands from zero is then exact. Before enough commands exist, start from the actual initial state. This is stronger than matching one observation. It requires access to the commands and the same law throughout.

1. Let g be the minimum number of factors of two in any nonzero state-dependent coefficient. Polynomial differences preserve agreement modulo 2ᵏ, and these coefficients lift agreement to 2ᵏ⁺ᵍ. Thus h = ceil(32/g) for g positive. A state-free update takes one step. The printed gain counts bits, distinct from the model's multiplier.
2. When g is zero, enumerate all 64 parity assignments of five taps and drive. If output parity is independent of the taps for each drive, both executions agree on their first bit after one tick. At k ≥ 1 every term of order at least two in the input differences is divisible by 2²ᵏ. Even formal first partial derivatives in every state variable suffice to gain one more bit. This proves a 32-step bound for [x(x−1)]²+u.
3. If the output has the same parity for all drives, all sites share that parity after the first tick. It suffices to check derivatives on that invariant subset. This proves 32 steps for x²(x−1). The tight bound is six. The first output is even, then the number of factors of two at least doubles each step. Seed 3 first reaches zero on step six. Adding unrestricted drive breaks the invariant. Constant drive 1 preserves a difference of 2³¹ between odd seeds because the derivative is odd there.

Reused intermediate results are safe because a value computed earlier at the same absolute tick had at least as many steps since its replay start. Its guaranteed low-bit precision meets or exceeds the new requirement. Every contributing tap at an intermediate tick satisfies that lower bound. The parity rule applies after the first step even when replay starts from arbitrary words. A zero horizon denotes no proof. The planner then advances continuously, including during gaps in demand. The cache still reserves capacity for 32 rows. A shorter horizon reduces replay work without resizing that allocation.

## A missed proof

For `gated`, y = (1−u)x²(x−1)+u. The pass falls back to continuous evaluation. The derivative is odd when x is odd and u is even. A uniform gain of one bit per tick would be false.

A stronger invariant proves recovery in 32 ticks. Let q be the low bit of u. All outputs have parity q. On the first step the factor x²(x−1) is even and 1−u contributes at least q additional factors of two. Thus both outputs agree on at least 1+q bits. On later steps let p be the common old parity. The derivative of x²(x−1) is even for p=0. Given k ≥ 1 matching bits, the polynomial therefore gains at least 1−p bits and multiplication by 1−u adds at least q. Starting with k ≥ t+p yields at least t+1+q bits, capped at 32. The bound follows by induction.

The test checks the low-bit cases and the exact two-bit horizon, independently of planning. No manual exception enables replay. This is a concrete target for a future analysis that associates a precision bound with each reachable parity.

## Evidence and costs

For each accepted example the reduced checker tries all 4⁶ assignments of five taps and input, and all four outputs modulo four. It checks unique solutions, the compiled value and inclusion of every essential two-bit tap. It also advances every distinct pair of three-site states under every common command, discarding equal pairs. The decreasing set either empties at the exact reduced horizon or stabilizes with persistent disagreement. `small_h=0` denotes the latter. A finite reduced horizon alone cannot certify 32-bit recovery.

The live test evaluates the original resolved equality directly, solving for the output via its residual at zero and one and checking the solution. This reference shares front-end binding with the compiler. It uses neither normalized coefficients nor the inferred support. For 19 laws, 97 sites, five moving keys and 129 revisions per law, all observed words, location changes, signed truth changes and consumer state agreed. The schedule includes same-time changes, empty masks and seam crossings. There were 2,451 revisions and 6,055 changed truth keys across runs. Ten laws obtained a total update, 14 used bounded replay and five ran continuously.

| Instance | State offsets | Safe ticks inferred | Total | Cell updates |
|---|---|---:|---|---:|
| ring, reversed | −1, 0, 1 | 32 | yes | 19,022 each |
| fast | −1, 0, 1 | 16 | yes | 8,936 |
| persistent | −1, 0, 1 | unknown | yes | 11,543 |
| reset, aliased | none | 1 | yes | 465 each |
| cancel | 0 | 11 | yes | 3,238 |
| wide | +2 | 16 | yes | 5,326 |
| mixed | −1, 0, 1 | 32 | unknown | 19,022 |
| square | −1, 0, 1 | unknown | unknown | 11,543 |
| evenSquare, eventual | 0 | 32 | unknown | 8,320 each |
| evenOnly, interrupted, gated | 0 | unknown | unknown | 11,543 each |
| driven | 0 | 16 | unknown | 4,551 |
| zeroFunction | 0 | 2 | unknown | 758 |
| pair | −2, +2 | 16 | yes | 12,615 |
| leftOnly | −1 | 32 | yes | 5,072 |

Continuous evaluation used 11,543 cells per law over 119 advances. The test deliberately requests cached replay whenever certified to exercise it. Counts exclude analysis, memory management, delivery and different per-cell arithmetic costs. They do not estimate elapsed time. Keep the cost decision separate from the legality of replay.

## How far does the inference generalize?

The sweep generates 512 typed instances of ax³+bx²+cx+d+su with a,b,c,d in 0…3 and s in {0,1}. An independent two-bit scalar pair enumeration found 96 recoverable and 416 persistent cases. The coefficient test proved 64. Restricting derivatives to reachable parity proved another 32. There were no disagreements.

For this family the classification extends to 32 bits. A nonconstant parity map permutes the two parities under fixed drive, so opposite parities never merge. Otherwise, if a derivative is odd at a reachable parity, a fixed command can sustain that parity because the drive is additive. Two starts there differing by 2³¹ retain that difference at every step. The remaining cases satisfy the positive proofs above. A state-dependent drive coefficient, as in gated, invalidates that completeness argument. Coupled laws, hidden native state, unknown timing, arbitrary relations and other arithmetic domains need separate reasoning.
