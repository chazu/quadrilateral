# Four answers for Quadrilateral

Research conclusions, 2026-12-26. The experiments exercise the front end, unifier, network and world.
For executable syntax, see [the observation guide](../observations.md). For implementation limits and policy choices, see [the production guide](../production.md).

**Keep typed feature structures as the common description. Give relations, observations and history explicit operations.** A law describes the admissible histories of a phenomenon. Each reader specifies which distinctions matter. Each evaluator must justify the answers and commitments it can make from the information it receives.

This follows the [original discussion](../../Brigadoon%20Triangle%20Language%20%282026-11-20%29.md#L1014-L1020) and the [design's distinction between meaning and evaluation](../../quadrilateral-design.md#121-semantics-and-algorithm). It supports a specific division of responsibility.

| Question | Answer for Quadrilateral |
|---|---|
| Does the relational model generalize? | Yes. Keep joint constraints through composition. An online commitment also needs a strategy. |
| Can observability be first-class? | Yes. Declare a typed query, the evidence it may read and the version it describes. |
| What limits exact refinement? | Two admissible histories with the same retained evidence must give the same requested answer. Corrections and restarts determine how long information matters. |
| Can typed feature structures unify the model? | Yes for record shapes, shared identity, laws and evaluation contracts. The host must interpret multiplicity, recursion, revisions and advancement. |

## 1. A relation can admit every input history and still be impossible to run

Consider a component whose first action must guess the next command. After seeing all commands, a solver can always construct a valid path. At the first boundary a live evaluator cannot guarantee a correct guess. The [causal test](../../proto/interfaces/CAUSAL.md) found 4,590 such gaps among 786,432 starts.

A kernel contract must identify the inputs, the observations available at decision time and who controls each choice. For each legal input, a kernel selecting one witness must be able to respond, and every possible response must satisfy the law. An exact inverse query also needs every legal answer. An enclosure must include all possibilities. Changing only the input fields changed choice safety for [547 pairs of descriptions](../../proto/interfaces/MODES.md).

For coupled components, retain the [joint boundary relation](../../proto/interfaces/COMPOSITION.md). Hide a coordinate only after its final use. For temporal composition, preserve the joint label and successor class from every member of a class. Validate the choice strategy separately. Use propagation for narrowing. A settled store alone cannot justify a witness. In the port test, 124 stores settled without any joint solution.

## 2. The query determines what counts as a change

Suppose two Boolean ports are individually unknown. A hidden gate makes them equal or opposite. Flipping the gate changes no scalar reading. It changes whether the two ports can both be true. In the [live test](../../proto/interfaces/JOINT.md), the relational answer changed on 25 revisions with an empty scalar difference.

Declare the smallest sufficient observation. A scalar needs its kind and [resolution](../../proto/interfaces/MEASURE.md). A correlation needs a joint relation. A path question needs an event or transition history. A type name, a binding and a value can be independent observations.

Publish a difference between two specified views. Include the subscription, predecessor, revision and valid time. Report changes to demand, lifetime, model and binding. Track the discarded portion of the log and signal restores. A reader that missed a revision needs the intervening changes or a replacement snapshot. [Two readers](../../proto/interfaces/DELIVERY.md) demonstrated the distinction between a fresh world sample and a synchronized replica.

Choose the publication unit explicitly. A failed world call can leave committed bases and time behind. A host promising all-or-nothing delivery for a call must isolate tentative state and buffer the frames. [Eight failures and retries](../../proto/interfaces/PUBLICATION.md) exercise this rule for a snapshot-capable fixture.

## 3. History is an input to computation

For evidence e, take the paths admitted by the declared laws and consistent with e. Project those paths onto the request. An empty result means inconsistency. A singleton authorizes an exact answer. Otherwise obtain more evidence, keep the alternatives or decline the stronger request. A reproducible choice cannot prove it recovers the actual past.

Dynamical forgetting makes old differences irrelevant to the answer. Identification rules out paths that disagree with readings. Both remove pairs that would defeat a decoder. The [dated evidence test](../../proto/observations/HISTORY.md) handles arbitrary omissions and a narrower requested projection. An external producer must still supply any reading that the abstraction cannot predict.

| Contract | Consequence |
|---|---|
| Restart after d steps with k editable entries | [An exact snapshot bound](../../proto/observations/RESTART.md) for finite observers. A short forgetting horizon can coexist with linear storage for contradiction checks. |
| Affine Boolean relations | [A space of possible differences](../../proto/observations/AFFINE.md) decides recovery without enumerating states. A 60-bit example needs 30 steps for one bit and 59 for the whole state. |
| Single-tap polynomial updates on wrapping words | [Two bits decide finite forgetting](../../proto/observations/PRECISION.md). A 32-bit law can require 63 steps. Distinguish a proved bound from available cache space. |
| Changing models | [Separate proofs can fail under alternation](../../proto/observations/SWITCHING.md). Include intervening maps and the allowed schedule in a joint proof. |
| Continuous signals with a rate bound | [A four-field summary](../../proto/interfaces/TRAJECTORY.md) decides one threshold query under appends. A fragment reusable between arbitrary endpoints can require a bit per interior reading. |

These results answer the [reification question](../../quadrilateral-design.md#73-abstraction-and-refinement) for exact requests. Approximation or selecting a plausible witness requires a separate declared obligation.

## 4. Which primitives should the host provide?

Use typed structures to describe a primitive's relation, timing, support semantics and effects. Resolve aliases and inherited laws once. Keep changing facts outside immutable feature nodes, consistent with [ADR 0007](../adr/0007-cells-outside-feature-structures.md). Keep monotone deduction inside a version and replacements at version boundaries, consistent with [ADR 0008](../adr/0008-epochs-and-monotonic-propagation.md).

| Operation | Meaning and execution rule |
|---|---|
| Match and join | Unify compatible records on shared paths. Discharge remaining equation records or refuse this evaluator. |
| Project and count | Sum the multiplicities of compatible witnesses. Expose membership only after consolidating all changes. |
| Revise | Apply signed insertions and retractions to one named predecessor. Include simultaneous changes on both sides of a join. |
| Deduce | For positive finite recursion, take the least fixed point. After deletion, remove affected proofs and rederive from surviving support. |
| Observe and seal | Expose an irrevocable answer only when every allowed completion agrees. Otherwise publish a revisable result or wait. |
| Advance | Read a prior version and relate it to the next one. Retain evidence until a proof covers all allowed future requests and edits. |

The [executable declarations](../../proto/interfaces/rules.quad) share one join body across four contracts.

```quad
paths: counted & { body: #Follow }
pairs: distinct & { body: #Follow }
reach: recursive & { body: #Follow }
advance: delayed & { body: #Follow }
```

For two compatible paths, `paths` returns two supports while `pairs` keeps one membership fact. Removing one support changes only the count. The `reach` query derives every finite path at the current boundary. The `advance` query takes one step from the previous state. Treating these last two as interchangeable changed [341 of 512 first steps](../../proto/interfaces/PRIMITIVES.md#positive-recursion-and-time).

Keep the distinction between a declared primitive and the code implementing it. Lower a recognized equality join to an [indexed matrix product](../../proto/interfaces/SHAPE.md). Use the complete finite matcher for other supported patterns. Reject an evaluator that cannot justify every obligation. A [numerical guard](../../proto/interfaces/PRIMITIVES.md#why-a-specialization-must-account-for-every-declared-law) also ruled out 27 matches that structural unification accepted. The implementation must account for every constraint.

A primitive should expose a reference meaning and a separately checkable specialization. The [existing operation mechanism](../adr/0029-a-library-law-names-a-kernel-operation.md) provides a precedent for retaining the law. Its overlap check cannot establish exact observation. The [native experiment](../../proto/interfaces/OPERATIONS.md) found nine changed threshold answers even with a conservative interval enclosure.

### Performance decision

Compile stable paths before comparing execution policies. On this machine a [32-key reader](../../proto/interfaces/DELIVERY.md#is-invalidation-worth-its-cost) with one changed output fell from 9.482 µs by name to 0.970 µs by cell. Invalidation then reduced the time to 0.724 µs.

For a [64-label join](../../proto/interfaces/SHAPE.md#when-is-a-signed-update-cheaper) with 2,048 occupied entries and full demand, two edits cost 1.277 µs incrementally versus 11.629 µs by dense recomputation. Replacing the whole support reversed the result, at 252.127 versus 14.037 µs. A single requested tuple favored direct indexed lookup. These measurements justify specialized evaluation and retaining a reference path. They do not select one universal backend.

## Scope and reproduction

Run `make research` for the combined research harnesses. Run `make precision` for the full coefficient sweep. The [research index](../../RESEARCH.md) links individual tests, benchmark commands, assumptions and falsifying examples.

The four answers give criteria for accepting or rejecting an evaluator. They do not promise efficient inference for unrestricted laws, general rollback, a distributed delivery protocol or a universal automatic model selector. The [production measurements](production-performance.md) compare the supported evaluators under declared workloads.

### Verification

The [production test record](../production.md#recorded-results) covers the runtime, public clients and executable.
For the 2026-12-26 experiment, the research suites and 310 runtime tests passed with Apple Clang 21, GCC 16.2 and Clang's address and undefined-behavior sanitizers. Each runtime run reported 1,893,031 checks. The GCC build used the installed Xcode SDK for its system headers. The full 65,536-law sweep passed. The whole-run regression script reported no differences in 70 kernel and 70 group cases in each of three modes. These were the default, `QUAD_CHECK=1` and `QUAD_LAWS=1`.
