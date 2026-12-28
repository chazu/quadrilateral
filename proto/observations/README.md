# Quadrilateral • What must a model preserve?

This research suite tests the contracts in [Four answers for Quadrilateral](../../docs/reports/2026-12-26-relational-model.md).
Use [the production guide](../../docs/observations.md) for source declarations, subscriptions and execution policies.
The [interface experiments](../../RESEARCH.md#first-class-observability) cover delivery, numeric observations and native dependencies.
[Joint queries](../interfaces/JOINT.md) show where complete individual readings lose information.

The design asks when we can switch representations (§7), what a relation buys us (§18) and how to separate information from change. This second series takes the declared observer as the reference point. It extends the [first series](../../RESEARCH.md) beyond one permutation. All results concern discrete, settled observations or finite traces. A counterexample rules out a universal claim. A passing finite experiment establishes only its stated scope.

Run `make observations` from the root. `make research` runs the research suites. `make test` also runs the production checks.
`make observation-bench` exercises the largest witness set and prints machine-dependent timings.
See [the focused targets](../../docs/build.md#observation-experiments) for individual experiments.

## 1. What generalizes beyond a deterministic relation?

**Projection generalizes. Forgetting witnesses can invalidate composition.** Write R(s,u,t,e) for a possible transition from s to t with control u and event e. A forward query fixes s,u. An inverse query fixes u,t,e. Both restrict the same set of rows then project. The answer can be empty or contain several witnesses. This definition works over arbitrary sets. It gives no guarantee of an efficient inverse evaluator.

[relations.c](relations.c) checks all 65,536 subsets of the 16 binary rows. Of those, 14,911 block some state/control pair, 64,911 branch on at least one pair, 58,975 have an ambiguous inverse and 256 are total deterministic functions. The first three counts overlap.

**When is state hiding safe?** Let B be a partition into blocks of equal observation. For each state and control record the set of (event, destination block) pairs. If every member of a block has the same set, a quotient transition from that block can be matched from *each* member. Induct on trace length, choosing a matching successor at each step. Projection gives the converse inclusion. This suffices for exact finite traces even with branching. For arbitrary partitions, equal trace languages alone need not imply this stronger condition.

For one merged block the test reduces to equality of enabled (control,event) labels. Exactly 10,000 relations pass. Starting with **both** states possible gives a weaker test. Follow each permitted label from the current set of possible states. An empty successor is a spurious history. Breadth-first search visits at most three nonempty sets, so exhausting them decides every finite length. The union model fails for 43,522 relations. The longest shortest failure has length three. Of the 22,014 that pass, 12,014 lose exactness if we require safety from each known member.

A single edge from 0 to 1 with no return illustrates the failure. The merged state can repeat its label forever. The fine relation can take it once. A one-step enclosure cannot justify committing an arbitrary multi-step history. These checks concern possible traces only. Probabilities, fairness and observable deadlock require other contracts.

**Differential composition.** Let composition count intermediate witnesses while retaining the two labels. For any finite integer-weighted relations, distributivity gives

```text
(R + d) ∘ (R + d) − R ∘ R = R ∘ d + d ∘ R + d ∘ d.
```

Threshold counts for presence after consolidation. Across 1,048,576 single-row toggles, all 64 output counts per edit agreed with full enumeration. Omitting the last term gave 524,288 wrong counts. A self-loop can join its own update. In 1,114,112 output positions support fell from two to one, so removing the projected fact would be wrong. This law covers a finite join. Recursive deletion with cycles still needs a separate fixed-point argument.

## 2. What is a first-class observation?

**A named, typed query over a settled world, with a defined change protocol.** A fixed plan A maps a successfully settled version x to a finite keyed relation O_A(x). Every subscribed key has one value. Unknown is a value. A missing fact means absence. This prototype has fixed keys. A model name, a resolved binding and the truth read through it are separate observations. Equality under A means exactly equal projected relations. A finer plan can expose more distinctions.

[views.quad](views.quad) declares requests as ordinary feature structures. Instance names supply stable keys. For example,

```quad
published: #Truth & { path: "out.result" }
where: #Target & { path: "source.signal" }
which: #ModelName & { path: "source" }
```

**Two distinct sufficiency tests**

1. *Prediction from an observation and a command alone.* For a deterministic command a, an updater U satisfying U(O(x),a) = O(a(x)) exists exactly when O(x) = O(y) implies O(a(x)) = O(a(y)). For partial commands also require equal definedness. Necessity follows by applying U to equal arguments. For sufficiency define U on any representative of each observed class. The condition makes the choice irrelevant. With branching use sets of possible outputs and retain correlations across steps.
2. *Maintenance with access to the settled world.* Let D contain every key whose value might have changed. Initialize by reading all keys. Recompute D, keep the complement and emit one removal for each old fact lost and one insertion for each new fact gained. Induction proves cache equality with a fresh projection. Recomputed keys agree by construction and the rest agree by the premise on D. Applying the consolidated difference to a correct replica therefore preserves exactness. This proof assumes complete invalidation. It does not infer it from the existence of a write log.

**The first test fails for truth alone.** With the gate false, either input bit gives false. Setting the gate true distinguishes the bits. More generally, [limits.c](limits.c) enumerates 54 configurations of two three-valued inputs, one three-valued gate and one two-way selector. Each command sets one domain or toggles the selector. Starting with equality of the published truth, split each class by successor classes for all ten commands. Induction gives exactly the distinctions observable within each command depth. The class counts are **3, 33, 54** at depths 0, 1, 2 and then stable. All 540 transitions were checked against the world and plan. Even a two-command guarantee needs all 54 distinctions for a predictor that receives only commands. A consumer receiving actual output differences has a different information budget.

**The second test passes on the supported fragment.** [watch.c](watch.c) resolves request paths and modes against the elaborated IR. For a watched Boolean cell, trace backwards through every propagator that can narrow it, adding its operands and model guards to closure. Include inactive alternatives. A change in the result needs a changed reachable base or guard when settlement is a deterministic function of those dependencies. Read logged bases and explicitly compare active models, since a switch can leave the base log silent. Binding observers follow their owner. Reject unresolved or incompatible requests and unsupported IR kernels and operations.

[watch.h](watch.h) separates plan, stream, frame and replica. The frame carries predecessor and successor revisions, world time and ordered changes. An empty difference still advances revision. Restore requires a caller-signalled full reread and a difference against the live cache, even if time moves backwards. This repairs a synchronized consumer across restore. A consumer missing frames needs a new snapshot. [observers.c](observers.c) tests gaps, repeats and wrong prior values, plus four malformed requests.

| Check on four subscribed keys | Result |
|---|---|
| All 81 three-valued input assignments, two switches per assignment, restore and six internal boundaries | 496 revisions, zero discrepancies |
| Dirty reads of watched values vs reading all four every time | 619 vs 1,984 |
| Changed keys and empty frames | 442 and 279 |
| Binding changed while truth stayed equal | 102 of 162 switches |
| Independent consumer matching signed records against typed gain/loss patterns | 880 facts, correct true count after every frame |

The 619 reads exclude log traversal, guard scans, matching and the oracle. This is a locality result. The [production comparison](../../docs/reports/production-performance.md) measures execution through delivery. The prototype supports up to 32 watches and 64 each of cells, propagators and owners. Keep the source, IR, world and plan alive. Keep logging continuous or explicitly resync. Only sample after successful settlement. Arbitrary native dependencies, evolving key sets, interval events between samples and durable subscription identity are outside this contract.

## 3. How far can abstraction and reification go?

**Specify the observer, horizon and recovery obligation together.** For a finite deterministic machine, partition by answers now and split by command successors as above. A class permits an exact representative through depth d precisely when its members agree through d. For nondeterministic traces, keep the set of witnesses consistent with the committed history. Intersect it with new constraints on refinement. An empty intersection calls for rejection or replay. If multiple witnesses remain, distinguish choosing any compatible one from recovering the original.

**A lower bound for arbitrary k.** In [limits.c](limits.c), state 0 always survives and on input 1 may also spawn a witness of age 1. Positive ages increment up to k and then expire. Ask whether age k is possible. A set of witnesses records exactly the last k input bits, with initial zero padding. Every set is reachable by supplying the corresponding k bits. The current output and k−1 more outputs on zero controls read those bits back in order. Thus all 2^k sets are distinguishable. An exact deterministic predictor needs at least k bits of state, even though the fine relation has just k+1 positions. A shift register meets the bound. Exponentially many distinct states need not require an exponentially large data structure.

**A tight recovery budget.** For h answers including the present, 0 ≤ h ≤ k, the top h bits suffice. New inputs cannot affect these answers, and different prefixes already disagree under zeros. There are exactly 2^h classes, each with 2^(k−h) compatible sets. Recovering the actual set requires at least k−h additional bits in the worst case by counting. Replaying the missing input suffix from the prefix attains the bound. This recovers the set of possible states, never the identity of a particular nondeterministic run.

The test checked every set at every h for k=16. At h=8, zero-filling the hidden suffix gave a compatible answer for the promised eight observations in every case. It recovered the actual set in only 256 of 65,536 cases and disagreed on the ninth answer in 32,768. Retaining eight bits recovered all 65,536 sets. These counts weight each history once. They are independent of any assumed workload distribution.

**Implementation cost.** The normal test checks every reachable set and both transitions for k from 1 through 16, and the benchmark adds k=20. Median CPU milliseconds over five runs of four million identical controls per method on a shared Xeon Platinum 8573C, GCC 14.2 at -O2. Construction includes transition checks. Timings exclude the independent distinguishability check.

| k | Explicit rows | Two 32-bit successors per row | Build ms | Lookup ms | Rolling ms |
|---:|---:|---:|---:|---:|---:|
| 4 | 16 | 128 B | <0.01 | 20.43 | 13.08 |
| 8 | 256 | 2 KiB | <0.01 | 18.73 | 12.43 |
| 12 | 4,096 | 32 KiB | 0.07 | 21.30 | 11.88 |
| 16 | 65,536 | 512 KiB | 3.73 | 64.60 | 14.22 |
| 20 | 1,048,576 | 8 MiB | 68.60 | 425.50 | 11.55 |

The same dense layout would take 8 GiB at k=30 by arithmetic. No such allocation was attempted. This family has a cheap symbolic representation. Other relations may lack one. Reassess cost after accounting for preserved state, history, reconstruction and invalidation. If the exact compressed representation costs as much as keeping the detail, keep the detail. For a shorter guarantee, schedule reevaluation before the first uncertified answer and declare how stronger requests will be handled.

## 4. Can typed feature structures provide the common model?

**Yes for the structure of facts and compatibility. Unification alone cannot maintain their changing extension.** For a finite product of representable ground values, encode each tuple as a typed record with labelled fields. Every finite relation is a set of these records. A partial pattern selects compatible rows. On shared ground fields, unification succeeds exactly for equal values, so it implements the compatibility test for a natural join. Hiding fields still requires projection and consolidation. This construction is exact but can require as many records as rows.

[contracts.quad](contracts.quad) and [structures.c](structures.c) exercise the actual front end. Each of 81 patterns independently fixes or leaves open four Boolean fields. Unification with the 16 ground rows produces match masks. Reusing them across 65,536 relations gives 5,308,416 queries agreeing with direct enumeration. Shared paths enforce unchanged state, link consecutive edges in all 256 row pairs and relate fine to coarse positions in all eight assignments. Typed signs and subjects reject incompatible changes. The live second consumer separately uses the same unifier on observed changes.

Two boundaries matter.

- **Correlation.** Only 81 relations equal one of those independent patterns. Path sharing already expresses additional relations. Generalizing the two records 01 and 10 with the current generalizer also admitted 00 and 11. An exact alternative must preserve the disjunction or an equivalent constraint. This counterexample concerns that operation, not every possible typed feature formalism.
- **Change.** Unification of a fact with itself is idempotent. Adding two supports then removing one must leave one support. Adding one then removing one must leave zero. An idempotent accumulator cannot distinguish the two histories. Matching a sign is useful, but the receiver still needs to interpret it. Multiplicity, fixed-point evaluation, time, commitment and replay require explicit operations or state.

## Follow-up completed

[Dynamic observation and exact refinement](DYNAMIC.md) tests changing subsets of compiled keys, model switching, recovery, refusal and costs. The fixed-plan measurements above still use the original all-keys subscription.
