# Which operations belong beside unification?

Keep one typed description of a row and its compatibility constraints. Give the surrounding relation explicit semantics for multiplicity and time. The [source](rules.quad) is ordinary Quad. [The compiler experiment](rules.c) uses the unifier to derive a finite join table. The host interprets the support and timing fields. The production front end gains no reserved words or mutable nodes.

## One rule, several interpretations

Each `#Join` names left, right and result arcs. A shared path enforces equality. `#Follow` matches the first target to the second source. `#Common` matches two targets. They project different fields. `#Alternatives` leaves the result target free and admits three outputs for every pair.

For each input pair i,j and output k, unify the body with the ground triple. Let J(i,j,k) be one for compatibility and zero otherwise. The result at k for finite weights a,b is

    F(a,b)[k] = sum over i,j of J(i,j,k) a[i] b[j].

This is a finite join followed by projection. Type compatibility remains idempotent. Multiplying and summing weights distinguishes one support from several. The table has nine input arcs on each side, with one nine-bit result set per pair. It represents every compatible result, including none. A dense compilation is cubic in the number of candidate rows for these equal-sized roles. It is an oracle and one evaluation choice for small domains.

The unifier also matches the program against execution contracts. Exactly one supported mode must match and no unsupported mode may match. A program that names closure while leaving support open could otherwise silently select presence. The test refuses it. The supported modes are an immediate count, immediate presence, positive set closure and a one-step set transition. The last two require distinct semantics even with identical matching tables.

## Signed changes

An immediate counted rule applied to a bag a on both inputs has the exact update

    F(a+d,a+d) − F(a,a) = F(d,a) + F(a,d) + F(d,d).

Distributivity proves this identity for integer weights. Consolidate an entire revision before testing for presence. Negative weights describe differences. The resulting stored counts must be nonnegative.

A count transition from 2 to 1 changes a counted query and leaves a membership query unchanged. An accumulator that only keeps the unified row cannot distinguish it from 1 to 0. Provenance outside the row or equivalent recomputation is necessary. [Provenance semirings](https://www.cs.ucdavis.edu/~green/papers/pods07.pdf) provide related algebra for positive queries.

Run `make primitives`. The harness checks every ground triple against independent field predicates. It enumerates all 3⁹ bags with each input count in 0 through 2. For each bag, it tries every legal single-copy edit and one simultaneous replacement of all counts by their complements to two. One replacement is an identity. The oracle directly enumerates three endpoint indices. These bounds keep integer arithmetic well within range.

| Body | Edits | Output positions losing some but not all support | Edits wrong without cross term | Edits wrong using just signs for membership |
|---|---:|---:|---:|---:|
| Follow | 255,879 | 401,436 | 98,318 | 126,882 |
| Common | 255,879 | 426,222 | 255,878 | 125,388 |

The complete updates matched every count and projected membership. These are adversarial enumeration counts. They give no estimate of a typical application's error rate. A second use of a relation in the same rule makes the cross term relevant even with one changed row.

## Positive recursion and time

The programs `reach` and `advance` have identical compatibility tables. They answer different questions. Write J(S,E) for the set of compatible results, with each fact present at most once.

- At the current boundary, `reach` is the least solution of S = E ∪ J(S,E).
- At the next designated boundary, `advance` takes S(t+1) = J(S(t),E(t)). Read both arguments from the old version. A correction to that version is a revision, not another tick.

The first rule grows a finite set. Starting from E, repeatedly join just the new facts with E. Every result has a finite proof. Conversely each proof of depth d appears by round d. This proves termination and leastness. Counting all proofs would not terminate on an accessible cycle. Even a self-loop has a proof of every positive length.

**Deletion.** The [experiment](recursion.c) uses a form of [delete and rederive](https://www.cs.ox.ac.uk/boris.motik/pubs/mnph19maintenance-revisited.pdf) specialized to one recursive operand.

1. For a removed set D, mark D and J(old,D). Close these marks using the old second operand. This reaches every fact with any old proof involving a removed occurrence.
2. Temporarily remove the marked facts. Every survivor has an intact old proof and so belongs to the new least solution. Some removed facts can also have intact proofs.
3. Seed the new computation with survivors, new base facts and all consequences of survivors with the new second operand. On insertion alone the last join needs only the inserted rows. Close under the new rule. Publish only the difference from the old solution.

Every seed has a valid proof. The final set contains the new base and every consequence of the rule. Thus it contains the least solution. Conversely every derived fact has a proof, so the two agree. This includes batches with simultaneous insertion and removal. A large deletion can still require rebuilding the whole component.

**Counterexample.** Start with a to b and b to b. Remove a to b. Rechecking local support from the old closure still allows a to b via itself followed by the loop. The true least closure contains only b to b. A nonzero local count does not prove a finite derivation after deletion.

Run `make recursion`. For each program the harness checks all 512 × 512 replacements of the nine possible base facts. An independent transitive closure on a graph of ground facts supplies the oracle. The last column tests the incorrect local deletion method on the 3⁹ deletion-only pairs, including identities.

| Body | Temporarily removed facts returned in this many edits | Edits retaining some old facts outside removal | Changed inputs with unchanged answer | Wrong deletion-only results |
|---|---:|---:|---:|---:|
| Follow | 206,268 | 86,184 | 22,344 | 9,618 |
| Common | 236,094 | 80,712 | 71,400 | 10,125 |

All corrected results and their signed differences agreed. With identity as the initial state, all 262,144 ordered pairs of input sets also gave the exact two-step relation. Of 512 first steps, 341 differed from instantaneous closure. A path of length two can be deducible now without having occurred in one step.

Keep recursion within a single version positive and finite for this guarantee. An explicit boundary can break a feedback loop when the declared law has memory. Adding a delay merely to schedule an inconvenient same-time cycle changes the meaning.

## Why a specialization must account for every declared law

A final negative control adds a numerical guard to the same path pattern. Its two constants require 2 ≤ 1. Structural unification still matches 27 of 729 triples. The ground matcher alone would report a nonempty answer to an impossible rule. This was a defect in the first version of the experimental table compiler.

The shared contract now inspects the front end's equation records, including inherited records inside substructures. Both the table and matrix paths refuse this program before evaluation. The structural observation compiler also refuses a request with an unhandled condition. An evaluator that does implement the extra law can instead discharge it explicitly. The [Boolean pass](../observations/AFFINE.md) and [polynomial pass](../observations/PRECISION.md) demonstrate two such specializations for different fragments.

Treat an unhandled obligation as a reason to reject an evaluator. It never justifies reporting absence or ignoring that obligation. A library can supply a separate evaluator with the required semantics.
