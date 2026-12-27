# When may a query answer before all inputs arrive?

An irrevocable answer is valid exactly when every admissible completion of the current evidence gives that answer. If two completions differ, the consumer cannot distinguish them yet. If they agree, it can return the common value. This criterion applies to a fixed version. A later version may change the answer.

This addresses the [monotonicity question](../../quadrilateral-design.md#85-monotonic-propagation-and-change) in a finite, local setting. [CALM](https://arxiv.org/abs/1901.01930) concerns distributed consistency. The tests here assume reliable delivery of final field values. They do not establish a distributed termination protocol.

## Progress and evidence

Each of nine ground arcs is pending, sealed absent or sealed present. A read reveals a field's final value. Sealed answers never change within this version. A pending message, a settled unknown truth and an absent fact have different meanings. In particular, the absence of a message cannot certify a negative fact.

For a monotone presence query, evaluate the known positives first. Then include every pending fact and evaluate again. If these two answers agree, every intermediate answer agrees by monotonicity. If they disagree and the two extreme completions are legal, the answer must wait. The reasoning also applies with the order reversed for an antitone query such as absence of a path.

For correlated inputs, check that the bounds enclose all legal cases. If at least one case exists, agreement still suffices. Disagreement need not mean ambiguity.

An exactly-one test needs more information. With all inputs pending there are zero two-step paths from a to c at the lower bound and three at the upper bound. Both give false. An intermediate assignment with just a to b and b to c gives true. The [experiment](early.c) finds 4,293 such invalid agreements among 19,683 partial assignments for this query.

Checking a count interval against the predicate is safer than comparing predicate values at the ends. Even a count interval can hide gaps. Suppose only a to a and c to c are present. If only a to c remains pending, the possible counts are zero and two.

## Deriving an observation policy

Run `make early`. The harness uses the [typed rules](rules.quad) to compute the answer for every full input and checks an independent path oracle. It enumerates all completions of each partial assignment. Equal answers form a stopping certificate. The compiler can then choose which unresolved field to read next.

For unit costs and uniformly weighted full assignments, define C(p) as the sum of remaining reads over all completions of p. It is zero at a stopping certificate. Otherwise try every pending field. Its first read costs one per completion. Add the two children's costs and take the minimum. Induction on pending fields proves optimality. Replacing sum by maximum and charging one gives the optimal worst case, potentially with a different policy.

For the best fixed order, keep only the subset of fields already inspected. Count how many full inputs still need another read after seeing that subset. Add the best remaining cost over choices of the next field. The count depends only on the subset because earlier stopping certificates persist. Both policies can stop as soon as the evidence determines the answer. The test executes them on every full input and checks their answers and cost totals.

| Query | Relevant fields | Best fixed total | Best adaptive total | Optimal worst case | Adaptive stops before all relevant reads |
|---|---:|---:|---:|---:|---:|
| Every ordered pair is reachable | 6 | 2,112 | 1,728 | 6 | 480 |
| Every vertex lies on a nonempty cycle | 9 | 3,430 | 2,414 | 9 | 510 |
| No path from a to c | 3 | 896 | 896 | 3 | 384 |
| Exactly one two-step path from a to c | 5 | 1,888 | 1,696 | 5 | 416 |

Each total covers 512 inputs. A field is relevant if flipping it changes some answer. The adaptive advantage depends on the question and distribution. The table counts reads. Planning visits every partial assignment and is exponential. There is no CPU speed claim.

**Decision.** Monotone deduction can publish a supported positive fact as soon as its premises are final. For a negative test require enough sealed information to rule out all witnesses. For arbitrary signed edits, the lower bound cannot assume an unsealed insertion will survive. Use provisional differences until an appropriate seal or maintain a versioned answer that allows retraction. Adding a delay changes the semantics. It cannot supply missing evidence.
