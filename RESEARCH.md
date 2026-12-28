# Quadrilateral research

The [seven milestones report](docs/milestones.md) records the objectives, acceptance checks and results of the completed research series. The [scale report](proto/plan/SCALE.md) gives the performance and adoption decisions.

The [production adoption record](docs/production.md) maps each result to the compiler, public C API, runtime and standard command-line tool.
Use [the observation guide](docs/observations.md) for programs and [the production comparison](docs/reports/production-performance.md) for measured costs.
Run `make observer-example` for an editable history. Run `make standalone-test` to verify a clean production build without the research sources.

Start with [Four answers for Quadrilateral](docs/reports/2026-12-26-relational-model.md). It connects the proofs, counterexamples and timings to the choice of computational primitives.

Run `make plan-demo` for [the unified executable](proto/plan/README.md). The [planner results](proto/plan/RESULTS.md) compare three exact methods and automatic selection on the same programs.

Run `make research` for the research suites or `make test` to include the runtime tests. Run `make precision` for all 65,536 controlled cubics.

## Original research plan

The first milestone defined claims an evaluator could fail. Keep the C runtime and use it as one implementation under test. The [design questions](quadrilateral-design.md#18-open-questions) set the agenda. The [original discussion](Brigadoon%20Triangle%20Language%20%282026-11-20%29.md#L1014-L1020) distinguishes the meaning of a law from the directions in which a kernel can evaluate it.

## Acceptance criteria

1. **Relational semantics** (questions 2, 3, 5, 9, 11). Enumerate a finite relation independently of elaboration. Compare every ground row with compiled, unified source including a typed port. Check forward and inverse projections, conservation at commit and sound narrowing under partial information. Try to disprove completeness and unconditional order independence.
2. **Differential semantics** (questions 3, 7, issues `quad-ijx.5`, `quad-atj.4`). Attempt to reconstruct observations from the base log alone. Maintain one recursive positive query with cell feedback. Compare each signed update with a fresh fixed point, including removal of multiple supports, cycles, model switches, lifecycle, restore and replay. Count global inspection separately from work in unrelated components.
3. **Fidelity** (questions 4, 6, 8, 10, issues `quad-ft5.1`, `quad-ft5.2`, `quad-h21.5`). Reuse the first relation. Check every block and input for trace and successor agreement. Require fewer blocks than states, at most two observable outcomes per block/input and exactly one for an exact deterministic quotient. Find an endpoint-only counterexample. Reconstruct only from reachable witnesses and invalidate a prediction on a mid-horizon input change before committing dependent work.

## Decisions

Defer the original design question about runtime selection during this milestone. Use one clock and the existing C interface. Keep new mechanisms in a prototype until they survive the comparisons. A counterexample is a result. Record the smaller surviving claim and the next obligation before expanding the language, choosing a differential backend or automating model selection. No domain demonstration is an acceptance criterion.

## Results on the first finite fragment

Run `make research` from the repository root. It builds the C harness and reads [the source relation](proto/semantics/relation.quad). The same checks run under `make test`. Each comparison exits nonzero on a mismatch. The negative controls intentionally require a counterexample. If the solver or log improves, review the corresponding claim and test together.

### 1. One meaning with distinct evaluation modes

**The finite fragment supports one meaning. Local inference misses some consequences.** A state consists of two nonnegative integers summing to two, a phase bit and a private tag bit. A typed port supplies a swap bit and whether time elapses. A swap exchanges the integers and complements both bits. A public pulse occurs on an elapsed swap from phase one. The observation is the first coordinate at the endpoints plus that interval event. A zero-duration identity is a constraint check, a zero-duration swap is a jump, and an elapsed step is an evolution.

[The independent predicate](proto/semantics/relation.c) uses conservation and permutation. The unified declaration uses arithmetic differences, shared paths and Boolean laws. The harness fixes the finite input universe and existentially hides intermediates. It checks both balanced and unbalanced candidates. The published language still relies on external code for the act of committing a transition.

| Obligation | Result |
|---|---|
| Exact agreement on ground candidates | 10,368 candidates, 48 admitted, zero differences |
| Forward, backward and partial projections | 144 checks retained the witness. The test permits extra possibilities |
| Range enclosure of the first output | 18 input boxes, 320 witness checks. The specialized projection also returned the tight interval hull |
| [Host transfers](proto/semantics/commit.c) | 24 zero-time map calls and 24 elapsed advances agreed with the relation and conserved the total |
| Mid-interval input changes | The evaluator recomputed 24 interrupted predictions. All matched a fresh run with the final control |

The last check uses two ticks per interval. The evaluator caches its control during prediction and declares that assumption. It publishes only at the second tick. A change at tick one therefore tests invalidation before commitment. This contract does not describe continuous forcing or independently advancing clocks.

[The Boolean harness](proto/semantics/logic.c) checked all 63 placements of NOT, AND and OR on three labelled cells, including aliases. All 7,875 comparable pairs of nonempty input domains preserved order under one application and each application contracted the store. Contradictions collapse to one inconsistent result. For this finite family, fair iteration terminates because each strict change removes a possibility. By monotonicity every common fixed point below the initial domains stays below every iterate under set inclusion. Fairness gives a common fixed point at termination, hence the greatest such point. A budget stop is outside this argument.

All 54,432 two-law networks agreed in both insertion orders and preserved all solutions. Yet 1,230 of 19,944 unsatisfiable cases settled without a contradiction. Another 1,728 satisfiable cases retained unsupported values. An odd cycle of negations is a short witness. Conflicting one-way copies also return different answers in opposite orders. This API counterexample lies outside the relational operator family. It does not depend on a compiler-generated conflict.

### 2. Changes to settled observations suffice for one recursive query

**A base log cannot determine the settled answer.** Staying in model A and switching to B can both emit zero base writes. The latter changes the selected binding and flips a derived condition. A consumer given only the old answer and that log cannot distinguish the two executions.

[The prototype](proto/semantics/delta.c) observes stable keys for model, port target, existence, input and condition, preserving unknown. An entailed Boolean emits a fact. Joining that fact with an edge yields support for the next Boolean. Inside an epoch this grows a finite set of facts and shrinks domains. For insertions, join old facts with new edges and newly proved facts with all edges. For deletions, rebuild the affected recursive component to remove circular support. Publish additions and removals only after closure. The test consumer applies each difference to its own state.

The harness checked all 512 combinations of six directed edges and three seeds under all nine single-bit flips and reversals. All 4,608 transitions and their reversals matched independent matrix closure. Counting setup and repositioning between inputs, maintenance made 26,456 join probes and zero in the disconnected partition after initialization. The checker inspected 19,457 partitions. The units differ. These counts establish locality under known partitioning. Measuring speed requires a separate benchmark.

Eight recorded world calls produced identical deltas on replay. They included multiple supports, deletion of the last support, a cycle and changes at the same world time. Restoring a snapshot over a different live view removed stale results. A separate run checked six internal boundaries. The observer combines the base log with explicit checks for a model switch and a change of existence. It matched a full read on all six, including four structural changes and two unchanged views. This uses hand-declared dependencies and one known binding per model. Automatic discovery of dirty partitions and a production change stream remain open.

### 3. Endpoint equality loses causal information

**Twelve states reduce exactly to six for the declared observation. Three suffice for endpoints alone.** [Partition refinement](proto/semantics/fidelity.c) begins with equal public coordinates and splits blocks with different event or successor signatures for any input. At stability, the same input gives the same event and next block for every member. Induction on input sequence length proves identical observable traces at every finite length. The tag can be forgotten. Phase cannot.

Unioning outcomes instead of splitting gives a sound three-block enclosure with at most two possibilities per step. At coordinate one a swap leaves the endpoint unchanged. Two successive elapsed swaps each permit a pulse in isolation, but after one pulse the phase is zero. A second consecutive pulse is impossible. An overlapping prediction can also omit a legal outcome. Both errors have executable witnesses.

Through depth four, the three-block model admitted 1,680 realizable prefixes and 270 impossible next extensions. The six-block model admitted 2,040 prefixes and zero impossible extensions. Counts start from each model's own blocks and stop at the first impossible extension. Reconstruction filters reachable fine states by the observed history, compares them to replay from all initial witnesses, and repeats seeded selection for four seeds. An empty set refuses reconstruction. Storing witnesses can cost more than retaining phase. This test does not measure runtime savings.

## Second series completed

[What must a model preserve?](proto/observations/README.md) tests every binary transition relation and compiles observation requests into a differential stream. It measures the information necessary for reification and checks where typed feature structures suffice. Run `make observations` for that series or `make observation-bench` to include the larger cost experiment.

## Dynamic observations

[The third experiment](proto/observations/DYNAMIC.md) changes subscriptions on a live world, checks exact differences against a continuously detailed run and measures reconstruction cost. Run `make dynamic` or `make dynamic-bench`. Typed observation demand drove exact switches. Replay concentrated work at refinement. Compact composition saved CPU on large vectors and still needed a full checkpoint. Keep model selection experimental until it also works for updates without compact composition.

## Nonlinear extension

[Nonlinear observation and refinement](proto/observations/NONLINEAR.md) separates evolution of an aggregate from exact recovery of hidden state and from additivity of edits. The ring experiment measures where each guarantee fails. Run `make nonlinear` or `make nonlinear-bench`.

## Multiple moving observers

[Shared causal dependencies](proto/observations/MOVING.md) tests automatic merging, temporal reuse and an online choice between sparse and continuous evaluation. Run `make moving` or `make moving-bench`. The crossover depends on observer motion, overlap, history retention and delivery cost. Bound memory and promotion latency before considering a production policy.

## Derivation from declared laws

[Law inference](proto/observations/INFERENCE.md) derives state dependencies, total updates and sufficient recovery bounds from inherited typed equations. Run `make infer` for the suite or `make infer LAW=gated` for a recoverable law that required a later proof by residues. A proved bound permits replay. Its cost still depends on the observation schedule.

## Recovery from observation history

[Three further results](proto/observations/RECOVERY.md) cover exact recovery for finite branching relations, full-state versus observation-history costs, and typed trajectory joins under signed law edits. Run `make recovery` or `make recovery-bench`. External readings can identify state that commands alone never recover. Their availability is an explicit premise.

## Observation history as a resource

Review of `b706d43` and `4015466` on 2026-12-26. Both passed `make test` (310 runtime tests, 1,893,031 checks, plus the research suites). An independent reverse search started with disagreeing endpoints and followed compatible predecessors through unordered state pairs, including equal pairs. Paths as long as the pair count imply a cycle. It reproduced 1,840 versus 35,712 and 117 versus 7,245 recoverable laws without and with readings. This supports the merge.

The polynomial proof gives sufficient command windows. The finite proof decides a minimum depth for two fixed evidence policies. Neither prices individual observations or settles which facts can expire while a reader stays ready. The passive benchmark needs a producer. On arm64 with Apple Clang 21 at `-O2`, 128 requests took 4.106, 2.287 and 2.237 µs for words, history and full planes respectively. At 256, words won. Layout explains much of the apparent gain. Exactness alone cannot select a policy.

### Plan and decision tests

1. Derive sufficient subsets of dated commands and readings from typed laws and a requested projection. Check all masks on small branching relations against explicit trajectories. Require a mixed example where neither commands nor readings alone suffice.
2. Minimize the long-run cost of keeping every sliding window sufficient. Prove a lower bound for arbitrary fixed schedules. Test whether repeating a cheapest single window attains it.
3. Treat corrections as changes to evidence at fixed simulated times. Compare incremental composition with fresh replay and cached prefixes. Check refusals, restored alternatives and signed differences. Measure update time and storage, including cases where the extra index loses.

Keep this work in the finite prototype. Only recommend an index or retention rule under the evidence, latency and cost assumptions it actually meets.

[The history experiment](proto/observations/HISTORY.md) derives sufficient sets of dated fields for a requested observation. Run `make history`. Forgetting and identification both eliminate pairs of paths that disagree on the answer.

[Overlapping windows](proto/observations/HISTORY.md#every-boundary-after-warmup) can require a higher acquisition rate than a single request suggests. [Correcting a history](proto/observations/HISTORY.md#correcting-the-evidence-at-a-fixed-endpoint) compares replay, prefix caches, relation products and a derived affine update. Run `make history-bench`. The best method depends on whether the law forgets a change and which edits the reader accepts.

[Storage under corrections](proto/observations/HISTORY.md#how-much-history-must-survive-arbitrary-corrections) gives a tight state count for arbitrary replacements without old values. A three-step forgetting horizon can coexist with memory that grows linearly in the editable history length. The extra information lets the reader detect contradictions after later edits.

## Closing the four project questions

The following plan guided the work on `research/relational-recovery`. The prototypes preserve the production interfaces. Require a precise success condition, an executable comparison and a failure case before recommending a mechanism.

1. **Refinement.** Derive a joint bound for a sealed prefix, recent corrections and a restart deadline. Check it against independent minimization. Test whether a symbolic law can avoid enumerating states.
2. **Relations.** Determine when an exact local abstraction stays exact after composition through typed ports. Include shared choices, feedback and missing transitions. Separate computing possible tuples from committing a choice.
3. **Observations.** Check which changes a declared reader must see across model and value changes. Deliberately challenge the dependency and delivery contracts against fresh reads of actual worlds.
4. **Feature structures.** Test a small set of operations on typed records against unification, full recomputation and a specialized evaluator. Include duplicate supports, cyclic deletion and time. Establish which operations need state and when to refuse a specialization.

Finish with a project decision for each question. Distinguish mathematical results, finite tests, measurements and remaining assumptions. A general negative answer can settle a question. Avoid choosing a production architecture from a single workload.

### Refinement after a restart

[The restart result](proto/observations/RESTART.md) gives the exact snapshot count for a sealed prefix, a moving interval of blind corrections and a deadline in new steps. For a fixed finite observer, the bit count either stays bounded or grows linearly with the editable interval. Checking inconsistent evidence can require linear storage even for a law that forgets in three steps. Run `make restart`.

[Affine Boolean laws](proto/observations/AFFINE.md) admit an exact symbolic test. It derives the effect of missing fields and correlated choices from elaborated equations. A 60-bit coupled law needs 30 steps for one target and 59 for full recovery. Run `make affine`.

[Model changes](proto/observations/SWITCHING.md) can prevent recovery forever even when both models forget in two steps. A joint guarantee must account for the permitted sequences, actual maps and which model facts the reader receives. Run `make switching`.

[The polynomial test](proto/observations/PRECISION.md) decides finite forgetting for single-tap integer polynomials on wrapping words. A two-bit calculation suffices for the classification. The sufficient replay bound can reach 63 for 32-bit words. Run `make precision`.

### Relational composition and authority

[The causal experiment](proto/interfaces/CAUSAL.md) separates possible histories from online commitments. Input assumptions, access to state and authority over each choice change which evaluators are valid. Run `make causal`.

[Composing typed ports](proto/interfaces/COMPOSITION.md) requires the joint boundary relation. Eliminating a field after its last use preserves support counts and gives a witness. The finite checks found 124 impossible stores that ordinary propagation did not reject. Run `make composition`.

### First-class observability

[Independent readers](proto/interfaces/DELIVERY.md) can survive log compaction when the host reports the discarded epochs. A world epoch alone cannot identify a branch after restore. Run `make delivery` for the evidence and negative controls.

[Quantity observations](proto/interfaces/MEASURE.md) show why kind, resolution and active binding belong in the query. Neither whole quanta nor 18-digit intervals detect every change to the other. Run `make measure`.

[Kernel observations](proto/interfaces/OPERATIONS.md) separate interval overlap, enclosure and equality under the requested projection. Run `make operations`. A native input slot can narrow a watched value without a base write. The prototype rereads affected keys conservatively.

[Publication boundaries](proto/interfaces/PUBLICATION.md) determine whether a reader can expose intermediate results. Eight failing multi-step calls advanced authoritative state before contradiction. A snapshot and private batch isolated the tested readers. Run `make publication`.

### Computational primitives over typed feature structures

[Typed join programs](proto/interfaces/PRIMITIVES.md) use the Quad unifier for compatibility, projection constraints and evaluation contracts. The host supplies integer weights and consolidates signed changes before testing membership. Run `make primitives`.

[Recursive deletion and temporal advance](proto/interfaces/PRIMITIVES.md#positive-recursion-and-time) need different operations on the same typed compatibility table. Use a least fixed point for positive deduction, rederive after deletion and read the previous version for a declared delay. Run `make recursion`.

[A live joint reader](proto/interfaces/JOINT.md) connects typed facts, positive closure and time to a real Quad world. In 25 revisions the exact relational answer changed with no changed scalar reading. Even a joint snapshot loses some temporal correlations. Run `make joint`.

[Shared feature paths](proto/interfaces/SHAPE.md) let the compiler recognize an equality join and derive matrix orientations without ground enumeration. Direct unification, ground masks and the derived product agree on four patterns. Run `make shape-bench`.

[On-demand and indexed evaluation](proto/interfaces/SHAPE.md#when-is-a-signed-update-cheaper) compare identical typed queries under sparse and broad demand. Each of four methods wins somewhere. An incremental join can lose badly on a large replacement. Run `make indexed-bench`.

[Early publication](proto/interfaces/EARLY.md) requires agreement on every legal completion. Monotone queries admit a simple bound. Testing for exactly one support can require stronger evidence. Run `make early` for adaptive and fixed-order read costs.

### Trajectories and refinement

[Continuous trajectory observations](proto/interfaces/TRAJECTORY.md) give exact event bounds for a scalar rate constraint. Four summary fields suffice for one threshold under appends. Endpoints alone missed a possible hit in 218,646 of 3,200,000 histories. Run `make trajectory`.

[A reusable trajectory fragment](proto/interfaces/TRAJECTORY.md#a-prefix-is-cheaper-than-a-reusable-fragment) can require a bit per interior observation despite a constant-size prefix summary. An interval index supports logarithmic-time corrections on a fixed grid. Run `make interior-bench`.

### Cost and dispatch

[End-to-end observation costs](proto/interfaces/DELIVERY.md#is-invalidation-worth-its-cost) include world updates and replica application. Binding identifiers once removes much of the apparent gain from skipping name lookups. Sparse invalidation still helped when one of 32 outputs changed. Run `make cost-bench`.

[Evaluator dispatch](proto/interfaces/MODES.md) depends on the requested direction and whether type identity remains visible. Unification alone cannot certify input coverage or guarantee all answers. Run `make modes`.

## Unified executable milestone

[Observation-driven execution](proto/plan/README.md) compiles Boolean laws and typed requests into one executable. It derives exact dependencies, joint answers, minimum replay windows and counterexamples. It validates evidence before eviction and switches between continuous, incremental and deferred evaluation. Run `make plan-test` for correctness and `make plan-bench` for the [measured tradeoffs](proto/plan/RESULTS.md).
