# Seven milestones for Quadrilateral

The [research conclusions](reports/2026-12-26-relational-model.md) describe what an evaluator must preserve. The first [executable planner](../proto/plan/README.md) already changes execution strategy for one finite law. It runs independent replicas and publishes the joint set of possible answers. These milestones extend that result to interacting phenomena and authoritative changes.

Work in order. For each milestone retain an executable reference, a case that should fail and measurements appropriate to the claim. Record which programs the proof covers. A refusal to optimize must leave a valid reference path available whenever the reference supports the program. Keep research results separate from decisions about production adoption.

## 1. Compositional planning

**Objective.** Derive a plan for connected phenomena from the laws and typed ports. Propagate demand backward from the requested fields. Preserve every distinction that an interaction can consume.

**Gain.** An observer can require detail in one part of a coupled simulation without forcing the same work everywhere. A joint fallback prevents independent choices from inventing combinations.

**Success criteria**

1. Derive and explain the boundary information and dependencies for each part. Remove distinctions only when every relevant context agrees.
2. Run different strategies on connected parts in one execution. Compare every joint observation and signed change with a continuous evaluation of the entire relation.
3. Demonstrate a case where separate evaluation loses a shared witness or breaks feedback. Keep the necessary group together or refuse the split.
4. Measure the cost of propagation and the work saved against uniform execution.

**Research.** [Exact joint projections](../proto/interfaces/COMPOSITION.md), [correlations invisible to scalar streams](../proto/interfaces/JOINT.md), [planner limits](../proto/plan/RESULTS.md#limits) and [typed interactions](../quadrilateral-design.md#91-typed-interactions).

## 2. Typed computational primitives

**Objective.** Make join, projection, support counts, signed replacement, positive recursion and temporal advance available to authors through declarations. Keep unification responsible for structure and shared identity.

**Gain.** Authors can express new computations without writing a C evaluator for each one. The compiler can specialize a common meaning and preserve a slower reference interpretation.

**Success criteria**

1. Run several source-defined computations through the planner on facts supplied by observations.
2. Preserve duplicate witnesses and remove membership only when the last support disappears. Test simultaneous edits and cyclic deletion against fresh closure.
3. Distinguish deduction at one boundary from a transition to the next. Reject unhandled equations, ambiguous timing and unsupported recursion.
4. Verify a specialization against the declared relation.

**Research.** [Typed programs and retraction](../proto/interfaces/PRIMITIVES.md), [compiling shared paths](../proto/interfaces/SHAPE.md), [direction and authority](../proto/interfaces/MODES.md) and [state outside immutable nodes](adr/0007-cells-outside-feature-structures.md).

## 3. Symbolic and quantitative evaluation

**Objective.** Give the planner alternatives to enumerating joint states. Derive dependencies, projections and recovery guarantees for supported affine relations, polynomial updates and quantity intervals.

**Gain.** A small proof can replace an exponentially large observer. The evaluator can use a quantity at the precision its reader requires.

**Success criteria**

1. Compile and run symbolic laws that exceed the original finite table limits. Compare small cases with enumeration and larger ones with independent evaluation.
2. Distinguish an exact bound, a sufficient bound, proven persistence and an unknown result. Detect inadequate history budgets.
3. Preserve units, interval enclosure and the requested resolution. Exhibit a case where interval overlap alone would authorize a wrong answer.
4. Measure work and storage alongside numerical agreement.

**Research.** [Affine differences](../proto/observations/AFFINE.md), [polynomial inference](../proto/observations/INFERENCE.md), [residue proofs](../proto/observations/PRECISION.md), [quantity observations](../proto/interfaces/MEASURE.md) and [kernel agreement](../proto/interfaces/OPERATIONS.md).

## 4. Temporal semantics

**Objective.** Declare interval questions and event windows. Connect predictions to their assumptions and derive safe advancement limits.

**Gain.** A coarse evaluator can skip work without missing an event between samples. A changed input can invalidate a prediction before another phenomenon relies on it.

**Success criteria**

1. Separate valid time, event time and the revision of a prediction. Distinguish impossible evidence, excluded events, possible events and forced events.
2. Recover an interior event missed by endpoint sampling. Check bounds against independent paths.
3. Interrupt a prediction inside its horizon. Reject stale use, recompute the affected answers and compare with fresh evaluation.
4. Prevent advancement past an unresolved interaction or the first uncertified boundary.

**Research.** [Continuous path summaries and corrections](../proto/interfaces/TRAJECTORY.md), [early publication](../proto/interfaces/EARLY.md), [time in the original design](../quadrilateral-design.md#10-time) and [conservative scheduling](adr/0006-conservative-scheduler.md).

## 5. Automatic fidelity management

**Objective.** Let a phenomenon offer multiple representations with explicit maps, validity conditions and costs. Select a representation from demand, causal dependencies and recovery evidence.

**Gain.** A simulation can release detail when it becomes irrelevant and reconstruct it when required. A declared refusal is preferable to silently inventing a past.

**Success criteria**

1. Derive or verify the abstraction, transition and reconstruction obligations of each model. Separate changing a representation from changing a law.
2. Automatically reduce and restore detail during a run. Preserve the requested joint answers and relevant invariants against a continuously detailed reference.
3. Challenge repeated switching, insufficient history and changes in demand. Reject a schedule that defeats otherwise valid individual certificates.
4. Account for retained memory, switching cost and peak reconstruction work.

**Research.** [Switching counterexamples](../proto/observations/SWITCHING.md), [observation history](../proto/observations/HISTORY.md), [restart bounds](../proto/observations/RESTART.md), [moving observers](../proto/observations/MOVING.md) and [model maps](adr/0010-models-and-switching.md).

## 6. Authoritative execution

**Objective.** Make the authority to select an actual successor explicit. Integrate causal decisions, atomic publication, lifecycle, corrections, snapshots and replay.

**Gain.** An analysis can describe several possibilities. A world that commits one must preserve its obligations and leave consumers with a consistent history after failures.

**Success criteria**

1. Require a causal choice under the declared input and authority contract. Reject a choice that requires knowledge of a future command.
2. Publish only after validating the whole declared unit of work. Inject late failures and verify that state, time, history and public answers remain unchanged.
3. Exercise starts, ends, corrections and restores. Verify identity, signed retractions and deterministic replay against a fresh run.
4. State which kernels and external effects the guarantee covers.

**Research.** [Causal strategies](../proto/interfaces/CAUSAL.md), [publication failures](../proto/interfaces/PUBLICATION.md), [delivery and restore](../proto/interfaces/DELIVERY.md), [deterministic runs](adr/0004-deterministic-runs.md) and [lifecycle](adr/0013-instances-start-and-end.md).

## 7. Scalability and production evaluation

**Objective.** Establish where the combined execution model pays for itself, where it loses and where parallel evaluation is legal.

**Gain.** The project can decide which mechanisms merit integration and which should remain specialized experiments. An explicit budget exposes costs that disappear in average throughput.

**Success criteria**

1. Compare identical workloads with strong fixed baselines across problem size, coupling, demand and edit density. Include validation and delivery in end-to-end comparisons.
2. Report elapsed time, work, memory, locality, promotion costs and tail latency. Separate setup from repeated execution.
3. Exercise independent work in parallel and compare outcomes and ordering with serial execution. Identify dependencies that require coordination.
4. Reproduce the checks from a clean checkout. Record adoption decisions, regressions and remaining limits without extrapolating beyond the tested workloads.

**Research.** [Existing planner workloads](../proto/plan/RESULTS.md), [bound-cell baseline](../proto/interfaces/DELIVERY.md#is-invalidation-worth-its-cost), [indexed joins](../proto/interfaces/SHAPE.md#when-is-a-signed-update-cheaper) and [earlier step-control work](reports/2026-11-26-step-control-of-the-rate-kernel.md).

## Evidence ledger

The implementation reports below record the tested scope of each result. The criteria above are the starting contract for this series.

1. [Compositional planning](../proto/plan/COMPOSITION.md) passed for the deterministic finite split, with a joint fallback. The sparse coupled case improved. Broad demand favored the whole evaluator.
2. [Typed computational primitives](../proto/plan/RULES.md) passed for counted and distinct joins, projection, positive closure, previous-boundary advance and membership pipes. Five policies produced identical signed rows.
3. [Symbolic and quantitative plans](../proto/plan/SYMBOLIC.md) passed for affine Boolean equations, wrapping integer polynomials and typed interval views. The profiles share the executable and retain different arithmetic contracts.
4. [Temporal semantics](../proto/plan/TIME.md) passed for scalar continuous paths with bounded speed. Explicit walks checked 11,025 event windows. A scheduled input revoked the old advance permission in all 72 interruption cases.
5. [Automatic fidelity management](../proto/plan/FIDELITY.md) passed for projections of deterministic finite laws. Tests checked 262,144 projections and 1,152 changes of representation. Promotion can exceed the continuous memory and work costs.
6. [Authoritative execution](../proto/plan/AUTHORITY.md) passed for full-state successor choice and isolated batches. The evaluator handled late contradictions, starts, ends, 384 corrections, checkpoint restores and deterministic replay.
7. [Scalability and production evaluation](../proto/plan/SCALE.md) compared 164 configurations across 18 workloads. [Parallel evaluation](../proto/plan/PARALLEL.md) preserved ordered changes. Large persistent updates benefited. Small queries and frequent promotions expose overhead and latency risks.
