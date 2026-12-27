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
