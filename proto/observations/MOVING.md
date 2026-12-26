# Moving observers on a nonlinear ring

Run `make moving` for the invariants and stress suite, or `make moving-bench` to add the timing sweep. The checks also run under `make test`. [moving.c](moving.c) instantiates 32 typed keys from [moving.quad](moving.quad). It shares [the update law](ring.h), the edge-based reference and the existing world observation protocol with the [nonlinear experiment](NONLINEAR.md). The timing suite uses the ordinary gain-two law. The [law inference experiment](INFERENCE.md) now derives its stencil and horizon from a typed equation and checks polynomial identity before selecting the optimized kernel. The planner infers overlap from requests. Arbitrary native kernels remain outside the inference pass.

## What gets shared

Each request selects stable observer keys and a ring index per active key. The site can move even when world time stands still. Compute one word per requested key and expose its high bit through a world cell. Send an ordered old/new location list alongside the signed truth frame. A consumer validates and installs both together. A move with equal truth changes only the location. Two observers at one site retain distinct identities.

Let h be the number of elapsed steps capped at 32. Each query needs the center at the last step, three sites one step earlier, and so on. An independent replay computes h² updates. Sort the requested positions once. At depth d from 0 to h−1, merge the intervals of radius d around those positions, splitting at the seam. The result is the exact union of structural dependencies for this evaluation, without algebraic simplification.

For each cyclic gap b between consecutive centers, the union covers min(b, 2d+1) sites in that gap, counting one endpoint. Thus the exact area contributed across all layers is k² + (h−k)b for k = min(h, floor(b/2)). Repeated centers contribute zero gaps. A single center has gap N. Empty demand has zero area. The area is computable in linear time after sorting. The check enumerates every subset on rings of size 3 through 10, comparing merged intervals and the formula with direct distance tests at every radius.

## Why temporal reuse is exact

The update multiplies a polynomial in the old words by two and adds identical external forcing. If inputs agree modulo 2ᵏ, outputs agree modulo 2ᵏ⁺¹. A replay can start from zero 32 commands back. Before then it starts from the initial state. At depth d an intermediate word only needs its low 32−d bits to agree with the true word. Its other bits can be wrong.

For each absolute simulation time store computed intervals in one of 32 circular slots. A previous demand at an earlier endpoint required at least as many correct bits at that same time. Subtract its stored intervals from the new demand before evaluating each layer. Induction over layers gives the required precision on retained and newly evaluated words. The endpoint is exact. Reset the slot on time reuse, discard coverage outside the newest request and invalidate coverage on leaving the cache policy. No backward time, edited history or law change is permitted without rebuilding this cache.

For a single point moving by at most one site per step on a sufficiently large ring, the previous cone fits inside the new cone at every shared time. The new tip costs one update and the remaining 31 layers each cost two. **63 updates suffice after warmup**, versus 1,024 independent updates. A test checks this count at every step for 508 steps, with two co-located keys crossing the seam.

## Online policy and its limits

Five policies use identical observation and delivery paths.

- `full` advances the whole ring each step.
- `separate` replays each requested cone independently.
- `shared` merges overlapping cones within the revision.
- `reuse` also retains valid coverage across revisions.
- `auto` chooses among full, shared and reuse using current geometry and displacement from the previous advancing request.

The selector estimates shared work from the exact union area plus an allowance for interval manipulation. The cache estimate uses the union in units of full cones, the number of keys and a penalty for large movements. The constants in `choose` came from exploratory timings. They depend on hardware and implementation. On a late switch to full, wait until accumulated estimated excess work covers h full passes. Leave full when estimated sparse work drops below 75% of one pass. The selector has no future trajectory labels. Rebuilding can still be costly and this rule has no optimality guarantee.

At 16,384 sites, the reuse and automatic implementations reserve 2 MiB for 32 word planes, compared with 128 KiB for two continuous planes. This excludes the input, zero seed, interval metadata, logs and world. The prototype allocates dense planes even when it fills only small regions. Counting computed cells alone understates cache and publication costs.

## Evidence

The stress trajectory exercises wraparound, co-location, simultaneous moves, activation, departure, empty demand, same-time revisions and large jumps. Each policy matched the independent full-state oracle on 2,048 revisions, 41,987 truth changes and 63,896 location changes including additions and drops. Of those, 22,214 were moves between sites with equal truth. Checks include full word agreement, exact ordered signed differences, replica contents, a count derived solely from changes, and rejection of malformed and repeated frames. A separate crossing case covers missed delivery and snapshot replacement.

The benchmark verifies 48 schedules × 5 policies × 512 steps before timing each combination. Timings rotate policy order across five runs. The following are median CPU microseconds per revision including demand planning, world updates, publication and replica application on a shared Xeon Platinum 8573C with GCC 14.2 at -O2. Initialization, trajectory generation, reference checks and the downstream count are excluded. Timings are noisy. The selector was tuned on exploratory runs with 4,096 and 16,384 sites. The 8,192-site scenarios were held out.

| Sites | Observers and motion | Full | Separate | Shared | Reuse | Auto |
|---:|---|---:|---:|---:|---:|---:|
| 4,096 | 16 spread | 7.077 | 22.194 | 17.488 | 9.877 | 7.340 |
| 8,192 | 12 random | 8.323 | 15.821 | 14.085 | 18.632 | 9.160 |
| 8,192 | 24 clustered | 13.355 | 32.719 | 9.978 | 9.516 | 9.970 |
| 16,384 | 16 spread | 16.818 | 24.987 | 17.698 | 10.373 | 10.737 |
| 16,384 | 32 clustered | 21.224 | 46.413 | 14.172 | 13.268 | 14.012 |
| 16,384 | 32 random | 20.412 | 47.105 | 37.249 | 51.274 | 21.373 |

Auto beat continuous evaluation in 33 of 48 schedules and was within 20% of the best fixed median or faster in 42. Under alternating clustered and random phases on 16,384 sites, the median of 32 measured entries into full evaluation was 372.524 µs, versus 22.297 µs for the immediately following step. A mean cost decision alone cannot enforce a response deadline.

The next test should account for available memory and maximum acceptable widening latency. Compare the current reconstruction with advancing a shadow ring for 32 steps before promotion. The latter trades extra work for a less concentrated cost. Validate it under reversals before promotion.
