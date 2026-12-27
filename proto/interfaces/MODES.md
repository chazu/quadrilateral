# Does a matching type authorize an evaluator?

No. The answer depends on the direction of the query, the result obligation and whether the interface exposes nominal type identity. Run `make modes` for [the experiment](modes.c).

## Dispatch rule

Let R be the required relation and E the relation of all results an evaluator may return. Select input fields I. For a ground input u, R(u) and E(u) are sets of possible joint results. Assume callers supply only inputs with nonempty R(u). If they can ask about invalid inputs, require the appropriate refusal there too.

| Task | Necessary and sufficient condition for each legal u |
|---|---|
| Commit any compatible witness with authority over the choice | E(u) is nonempty and contained in R(u) |
| Enumerate all possible outputs exactly | E(u) equals R(u) |
| Enclose possibilities | R(u) is contained in E(u) |

These follow by considering each missing or extra answer. A missing input blocks a call. An extra output can violate a commitment. A missing output can invalidate an inverse query or an enclosure. Equality is equivalent to both choice safety and enclosure under the premise. Counts require equality of weights too. For multiple boundaries, apply the [strategy](CAUSAL.md) and [continuation](COMPOSITION.md#across-boundaries) tests. The rule assumes E describes actual behavior. Merely declaring E does not verify native code.

**Direction matters.** Suppose R accepts every Boolean triple (x,y,z) and E fixes x to false. If x is an input, E rejects a legal call. If only y is an input, E makes a legal choice but omits possible outputs. Conversely if R fixes x and E accepts every triple, the extra inputs of E are harmless when the caller supplies x. A global inclusion test in either single direction cannot capture this distinction.

## Evidence

[Three Boolean fields](modes.quad) admit 27 independent patterns, nine more with one shared pair and one with all three shared. The harness uses each pattern both as R and as E. It tests all six nonempty proper input subsets. For each pattern, it checks the unifier against direct predicates on all eight ground triples. It then compares input and output sets. Independently it unifies each legal input into both patterns and checks subsumption, which asks whether one description includes the other.

| Test | Cases out of 8,214 |
|---|---:|
| Some common ground row | 4,494 |
| Safe one-step choice | 1,317 |
| Exact enumeration on legal inputs | 579 |
| Enclosure | 1,152 |
| Safe choice missed by requiring E globally contained in R | 789 |
| Unsafe choice accepted by that same global test | 624 |

For 547 of the 1,369 ordered pairs, changing only the input subset changed the choice result. With direct sharing on the same row type, conditional subsumption agreed with every choice and enumeration result.

## Nominal identity is a separate observation

Repeat with specialized named types imposing the same field equalities. Every projected ground table is identical. But `#SameXY` and `#SameYZ` have no common declared subtype in this hierarchy. They cannot unify with one another. A generic ground row 000 or 111 unifies with each separately. The type that enforces all three equalities inherits from `#SameXY` and `#SameXZ` only.

Direct structural matching now rejects 34 ordered pairs with overlapping Boolean projections. Global subsumption misses 33 inclusions. Conditional subsumption misses 75 legal choices and 141 exact enumerators under the field-only interface. It accepts no false positives in these tests.

This is a difference in contracts. If the consumer requires one record of both named types, structural incompatibility is decisive. If the consumer requires only the visible fields, verify the [projected relation](COMPOSITION.md#one-boundary). Unifiability with a common less specific description does not imply compatibility with each other.

**Decision.** Keep typing as a gate for the evidence and interface actually required. Discharge remaining equations and check the evaluator's direction and observation guarantee. A failed specialization should leave the declared relation available to another evaluator.
