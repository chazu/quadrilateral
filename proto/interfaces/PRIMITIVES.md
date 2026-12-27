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

Distributivity proves this identity for integer weights. Consolidate an entire revision before testing for presence. Negative weights describe differences. The resulting stored counts must be nonnegative. A count transition 2 to 1 changes a counted query and leaves a membership query unchanged. An accumulator that only keeps the unified row cannot distinguish it from 1 to 0. Provenance outside the row or equivalent recomputation is necessary. [Provenance semirings](https://www.cs.ucdavis.edu/~green/papers/pods07.pdf) provide related algebra for positive queries.

Run `make primitives`. The harness checks every ground triple against independent field predicates. It enumerates all 3⁹ bags with each input count in 0 through 2. For each bag, it tries every legal single-copy edit and one simultaneous replacement of all counts by their complements to two. One replacement is an identity. The oracle directly enumerates three endpoint indices. These bounds keep integer arithmetic well within range.

| Body | Edits | Output positions losing some but not all support | Edits wrong without cross term | Edits wrong using just signs for membership |
|---|---:|---:|---:|---:|
| Follow | 255,879 | 401,436 | 98,318 | 126,882 |
| Common | 255,879 | 426,222 | 255,878 | 125,388 |

The complete updates matched every count and projected membership. These are adversarial enumeration counts. They give no estimate of a typical application's error rate. A second use of a relation in the same rule makes the cross term relevant even with one changed row.
