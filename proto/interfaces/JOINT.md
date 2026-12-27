# A complete stream of scalar changes can miss a relational change

A first-class query must specify **which values can occur together** whenever a downstream computation needs their correlation. The original 496-revision result establishes faithful delivery of individual settled fields. That contract can be too weak even when no message is lost.

Run `make joint`. [The live experiment](joint.c) connects a Quad world, the compiled [scalar subscription](../observations/watch.c), [joint projection](projection.c) and [typed rules](rules.quad). It uses no domain model.

## A silent change

Inputs p, gate and r are Booleans. The law makes q equal to p XOR gate. When p is unknown and r is false, changing gate from false to true changes neither p nor q as a scalar. Both remain unknown.

- With gate false, possible pairs (p,q) are 00 and 11.
- With gate true, possible pairs are 01 and 10.

True p supports a to b. True q supports b to c. Either also supports a to a. With gate false, a to c is possible in the positive closure and a to a is uncertain. With gate true, a to c is impossible and a to a is certain. The scalar difference is empty in both a no-op and this edit. No scalar-only consumer can always distinguish the two.

The lower relation uses only true supports. The upper relation uses true and unknown supports. A positive query preserves inclusion. Its lower answer is therefore contained in every feasible answer. Its upper answer includes every feasible answer. For a nonempty set of alternatives, agreement proves an exact result. When the bounds differ, either retain uncertainty or request the joint projection. An empty set of alternatives needs an inconsistency result first.

## Experiment

Each observation declaration carries a ground arc. The compiler matches it to exactly one finite row by unification. Several keys can support the same row. The scalar reader applies signed changes to two count vectors, thresholds each after consolidation and repairs both closures. It never treats unknown as false.

For the exact query, the compiler keeps the three distinct subscribed cells in the projection and hides the gate and inner cells. The experiment reads bases afresh on every revision, even with an empty scalar frame. The producer sends a signed difference of feasible tuples. A second reader applies it at the matching revision and evaluates the closure separately per tuple. Intersection gives necessary facts and union gives possible facts. The materialized tuple set is small here. Forgetting it after taking the union of input arcs would let mutually exclusive alternatives prove a path together.

The oracle enumerates p, gate and r directly. It checks nonempty paths of lengths one through three, sufficient for three nodes. Every ordered pair of the 27 input domain assignments runs, plus the two initial states of the counterexample. The compiled projection had 78 gates and at most four cells per joint scope.

| Check | Result |
|---|---:|
| Revisions | 1,460 |
| Revisions with equal lower and upper closures | 432 |
| Revisions where scalar bounds were strictly looser than the exact pair of answers | 163 |
| Exact closure changed despite an empty scalar difference | 25 |
| Revisions with tuple insertions / removals | 1,211 / 1,209 |
| Wrong joint answers | 0 |

These counts include revisiting stores. They do not estimate the frequency of the problem in a simulation.

## Across time

All 729 two-step comparisons also agreed for independently replaceable input valuations. The consumer follows the first relation once and the second once, quantifying over the possible tuple at each time.

Independent replacement is a premise. With gate true and r false throughout, one can choose p true then false to traverse a to b to c. If p must persist across steps, this path is impossible. The joint tuple sets at both boundaries are identical under the two contracts. The test checks the difference. Carry a shared witness, or compose the transition relation with the history, before projecting such a variable away.

**Decision.** Use the cheapest proved query that preserves the downstream comparison. Scalar truth, a set of jointly feasible rows and a relation between successive versions have progressively different obligations. Make the difference explicit in the typed contract. Never infer that a join is unchanged from the absence of scalar differences alone.
