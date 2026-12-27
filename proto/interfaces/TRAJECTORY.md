# What happened between samples?

A reader may know every sampled state exactly and still miss an event. For a scalar signal with a declared rate bound, one can compute the exact set of possible event answers without choosing a trajectory.

Run `make trajectory` for [the checks](trajectory.c). [The Quad laws](trajectory.quad) state the projected segment relations. The host interpretation is a continuous signal, not a claim that Quad executes a continuous solver. The experiment uses small integer values in normalized units.

## A relational law over a whole segment

On each segment let the signal be any continuous function whose change in absolute value between any two times is at most r times their separation. This is a Lipschitz bound. It permits reversals, constant paths and any slower motion. Write c for r times segment duration. Assume c ≥ 0. Observations give closed intervals at segment boundaries. The event is reaching **at least** T at any time, including the endpoints.

For endpoints x,y the necessary and sufficient relations are

    feasible     |y−x| ≤ c
    can hit      feasible and 2T ≤ x+y+c
    can avoid    feasible and x<T and y<T

Straight interpolation proves feasibility and avoidance. At any interior position, the value can rise at most by the movement already available from x or the movement remaining to y. The smaller of these two upper bounds reaches its maximum (x+y+c)/2 where they meet. Following that upper envelope is itself legal. With c=0 the endpoints coincide. Thus the hit condition is exact. These are projections of the trajectory law, not three competing algorithms for evolving one chosen signal.

For instance, zero endpoints and c=4 admit a flat path and a path reaching two at the midpoint. No endpoint-only record distinguishes the actual paths. A reader requiring the actual event needs more evidence or a stronger law.

## A sufficient and necessary history summary

For one fixed threshold keep the current feasible interval [L,H], the lowest endpoint A admitting a past hit, and a flag F that all paths hit. Use infinity for an absent A. Inconsistency is a separate absorbing state under appends. Initially intersect the observed interval with [T,∞) to find A. Set F when the observed lower bound is at least T.

Given budget c and the next observation [l,h], compute

    L' = max(l,L−c)
    H' = min(h,H+c)
    A' = max(L', min(A−c, max(T,2T−H)−c))
    F' = F or L' ≥ T

If L' exceeds H', report inconsistency. If A' exceeds H', replace A' by infinity.

The image of the old interval gives the new interval. By induction the endpoints admitting a prior hit form the suffix [A,H]. They can reach any feasible y at least A−c. For a hit on the new segment, the largest usable start is min(H,y+c). Substitution in the hit inequality gives both y ≥ 2T−H−c and y ≥ T−c. Their union with prior hits gives the formula for A'.

If F is false, every feasible old endpoint below T admits an avoiding path. For a new feasible y below T, choose the predecessor max(L,y−c). It is below T because F false implies L<T. Join by straight interpolation. This proves the invariant and the flag update.

The summary returns inconsistency, impossible hit, possible but uncertain hit, or forced hit. It retains the correlation with the endpoint. At T=2, start at zero or one, use c=3 and observe [0,1]. Both records now permit [0,1] and give an uncertain hit. Their cuts A are one and zero. A later observation of zero at zero movement rules out a hit for only the first record.

**Minimal distinctions.** Two normalized summaries that differ can be told apart by a zero-movement continuation fixing the endpoint. Such tests identify the feasible interval, the subset admitting a hit and the subset admitting avoidance. Conversely equal summaries answer every continuation by the recurrence. This proves a minimum in distinguishable states. A fixed number of real parameters does not imply a fixed number of bits for arbitrary precision.

## Independent evidence

The harness stages 800 ground queries into actual Quad networks for the hit and avoidance laws, including negative budgets. The independent oracle walks one unit of available movement at a time by −1, 0 or +1. It keeps the endpoints reached with and without a hit separately, allowing excursions outside the sampled range.

For the integer data this walk is sufficient. The real recurrence has integer bounds and cut whenever finite. Attainable hit endpoints therefore have integer predecessor witnesses for integer queries. The segment inequalities permit an integer walk via the threshold if needed. For avoidance an integer endpoint below the threshold permits an integer predecessor below it. Conversely every unit walk interpolates to a legal continuous path. The proof for real intervals above does not depend on this discretization.

The test checks four samples with all closed intervals on {0,1,2,3}, three budgets in 0 through 3 and thresholds 0 through 4. At every prefix it compares both sets of feasible integer endpoints, not just the verdict.

| Complete histories | Count |
|---|---:|
| Inconsistent | 926,050 |
| Hit impossible | 406,718 |
| Hit possible and avoidable | 540,888 |
| Hit forced | 1,326,344 |
| Total | 3,200,000 |

Checking only sampled endpoints missed a possible hit in 218,646 cases. It changed the set of endpoint and event alternatives in 268,356 cases, including histories whose current verdict still agreed. These are counts over possible histories, not rates of missed events in a simulation.

**Decision.** Keep trajectory semantics for interval questions. Permit a local evaluator to use a proved sufficient summary. Changing the query, admitting jumps, prescribing a specific evolution or correcting the interior of a sealed history requires another argument.

## A prefix is cheaper than a reusable fragment

A prefix starts from a specified prior. A reusable fragment must answer after a context constrains **both** ends. No constant-bit exact summary works for the second contract, even for the single threshold zero.

Give the fragment movement length n+1 and unit budget between integer positions. At each interior position j put a reading [−(n+1), Hⱼ], where Hⱼ independently equals zero or −1. To test position j, fix the left endpoint to −j and the right to j−(n+1). Any path hitting zero must use the entire rise and fall budget. Its peak can occur only at j. The path −|t−j| works exactly when Hⱼ is zero. A straight avoiding path always exists. Thus these n contexts read back all n independent bits. There are at least 2ⁿ distinguishable fragments. The experiment recovers every one of the 1,024 ten-bit records.

## Correcting a reading without replaying the entire history

[The correction experiment](interior.c) uses movement coordinates t₀ through tₙ₋₁, with tᵢ=i. A reading at tᵢ gives [lᵢ,hᵢ]. The threshold is fixed. For general nonnegative rate bounds one can change variables to accumulated movement. A zero movement interval forces equality. The executable index assumes equally spaced unit positions and bounded integer data.

The largest possible signal is the lower envelope of the upper constraints

    U(t) = min over i of hᵢ + |t−tᵢ|.

It is itself Lipschitz with constant one. Every feasible signal lies below it. Therefore feasibility is equivalent to lᵢ ≤ hⱼ + |tᵢ−tⱼ| for every ordered pair. If feasible, a hit is possible exactly when some U(t) ≥ T. A hit is forced exactly when some lᵢ ≥ T. Otherwise clip the feasible signal from above at the maximum lower bound. This preserves every constraint and avoids the threshold.

The index combines two calculations.

1. For feasibility, store extrema of lᵢ±tᵢ and hᵢ±tᵢ for each block. Across adjacent blocks left and right, compare the maximum left lower-plus with the minimum right upper-plus. Compare the maximum right lower-minus with the minimum left upper-minus. These two tests cover every new ordered pair. Also keep the largest lower bound.
2. Each hᵢ below T forbids a hit in the open interval centered at tᵢ of radius T−hᵢ. Add one to the coverage count in that interval. An uncovered point permits a hit. With integer positions, thresholds and bounds, any nonempty closed complement contains an integer point. The strict ends matter for a peak exactly at T.

Changing one reading retracts its old exclusion, inserts the new one and repairs the feasibility summaries. The root gives the verdict. A balanced tree with interval additions and subtree minima uses O(n) words and O(log n) time per edit. The independent prefix recurrence agreed on two million replacements and all reversals at four positions. Those cases include contradictory histories and overlapping exclusions. Run `make interior` for the checks.

### Costs and a stronger control

Run `make interior-bench`. The two schedules use readings with lower bound −2 and upper bound −1 or zero, with T=0. Each pair of edits opens and closes a possible hit at a changing interior location. With a prior opening at position zero, the answer stays uncertain even during a close. Without it the verdict changes on every edit.

The prefix cache stops after an unchanged summary. The special count method only works under this restricted input promise. At integer positions a −1 cap excludes just that position. Hence a count of zero-valued caps decides whether a hit is possible. Every history permits avoidance. A larger negative radius would invalidate this shortcut.

Median nanoseconds per correction over seven trials rotating method order on Darwin arm64, Apple Clang 21 at `-O2`. Each trial warms 64 edits and times 2,048. The harness checks every answer after timing. It excludes initialization, compilation and delivery.

| Positions | Prior opening | Replay | Prefix cache | Coverage tree | Special count |
|---:|---|---:|---:|---:|---:|
| 64 | no | 149.4 | 80.1 | 37.6 | 1.5 |
| 64 | yes | 149.4 | 6.3 | 37.6 | 1.5 |
| 512 | no | 1,227.1 | 621.6 | 56.2 | 1.5 |
| 512 | yes | 1,226.6 | 6.8 | 55.7 | 1.5 |
| 4,096 | no | 9,653.8 | 4,943.4 | 90.8 | 1.5 |
| 4,096 | yes | 9,638.7 | 6.3 | 87.9 | 1.5 |

At 4,096 positions the sample array uses 32,768 bytes. Including that array, prefix caching uses 98,304 bytes and the tree 294,912. The special count adds one counter. These are payload sizes. Small times are sensitive to compiler and clock effects. Replay and prefix compute richer endpoint information than the requested verdict. The tree demonstrates an improvement for general edits that propagate far, with extra storage. It loses on rapidly stabilizing prefixes and to the restricted count. No universal representation wins.
