# Production observation planner

Quadrilateral compiles typed observations into queries, dependency lists and execution plans.
The runtime evaluates the plans in `libquad`. The [`quad` command](cli.md) exposes the same queries, evidence contracts and verification modes.
Start with the [observation guide](observations.md) or the [public C client](../examples/observer.c).
The [research milestones](milestones.md) explain the proofs and counterexamples. The [production measurements](reports/production-performance.md) compare the implementations on the same requests.

## Try a correction

~~~sh
make -j6 all
p=examples/observation-history
build/quad check "$p.quad"
build/quad explain "$p.quad"
build/quad run "$p.quad" --trace "$p.trace" --verify
make observer-example
~~~

At tick 5 the current bit is one. The previous bit is unknown.
The client prints the hexadecimal mask `a`, which admits tuples 1 and 3.
A late reading at tick 2 rules out tuple 1. Revision 4 replaces two dated answers and leaves the clock at tick 5.
The [trace](../examples/observation-history.trace) also tries a contradiction and restores a checkpoint.
Use [the trace reference](cli.md#finite-traces) to distinguish a step number, a valid tick and a publication revision.

## Public interfaces

| Header | Purpose |
| --- | --- |
| [ir.h](../include/quad/ir.h) | Compile source, inspect the intermediate representation (IR) and instantiate a world. |
| [observe.h](../include/quad/observe.h) | Subscribe, sample a settled world, apply signed revisions and recover after a delivery gap. |
| [plan.h](../include/quad/plan.h) | Query joint tuples, retain evidence, correct a reading and control execution. |
| [relation.h](../include/quad/relation.h) | Count supports, retract evidence, run typed joins and query individual results. |
| [time.h](../include/quad/time.h) | Predict crossings, inspect permits, correct samples and seal a history. |
| [symbolic.h](../include/quad/symbolic.h) and [word.h](../include/quad/word.h) | Maintain affine beliefs, evaluate wrapping laws and sample mixed ports. |
| [fidelity.h](../include/quad/fidelity.h) | Inspect proofs and switch certified representations. |
| [authority.h](../include/quad/authority.h) and [world.h](../include/quad/world.h) | Commit, restore, validate consumer journals and publish isolated batches. |

Keep the compiled program alive while a monitor, subscription or session borrows it.
Applications compile against the public headers in `include`. Link with `build/libquad.a -pthread -lm`.
If the application uses the standard kernels, link `build/libquadkernels.a` before `build/libquad.a`.

## Execution defaults

| Contract | Default | Explicit choices and reason |
| --- | --- | --- |
| World output | Print public cells for a program without observations. | Declare observations to select named results. Use `--show` to request cells explicitly. |
| Scalar observations | Read the settled network. Signed streams track dependencies and invalidate uncertain bindings. | Use `--changes` for revisions or `--scan` to reread every requested field. A dense scan can take less time. |
| Finite relation | A query preserves complete tuples. A CLI trace uses one worker and incremental evaluation. | `qp_open` and `--policy continuous` keep the full reference. Incremental evaluation shares identical states and handles widening without replay. |
| History | Retain declared raw commands and readings. Keep a validation checkpoint for editable histories. | Request deferred or automatic execution to release state after a proof. Wide requests can cause large recovery delays. |
| Connected laws | Evaluate the joint relation. | Request composed execution to use proved message classes. Keep shared choices and feedback together. The whole table can be faster. |
| Typed rules | Check each match against the unified body and its guards. Select an index or scan by affected terms. | Use `qrel_method` for a control. Use `qrel_point` for one immediate result. Closure settles within a boundary. A delayed rule reads the previous boundary. |
| Affine bits | An explicit affine plan maintains a point and a basis of differences. | Verification eliminates the old state independently. The 32-bit chain recovers its target before its full state. |
| Unsigned words | An explicit word plan maintains the full vector. | Request incremental, deferred or automatic updates. A closed total can avoid all site visits. On 17 sites, full evaluation beats a 63-step replay. |
| Quantity operations | Keep the observed source laws and audit the native answer. | `--laws` bypasses operations. `--check-kernels` refuses incompatible projections. |
| Predictions | The world scheduler enforces the earliest safe boundary. | Request a prediction for a conditional answer. Direct advancement costs less for endpoints alone in the clock example. A stale permit cannot authorize a step. |
| Models | Use explicit maps and declared transition conditions. | `--policy fidelity` enables explicit certified changes. `--policy auto` can choose by demand and cost. Frequent switches cost time in the fidelity example. |
| Authority | Observation grants no choice rights. | Declare a fully informed owner and use `--commit` or `qa_commit`. The strategy must survive every permitted input. |
| Parallelism | One caller owns the clock and publication. | Request up to 16 workers. Only proved independent lanes can split. Compare with the best serial policy before adding workers. |

### Resource limits and fallback

- A finite program admits six Boolean registers, three command bits, three reading bits and six answer fields.
  It supports up to 1,048,576 replicas and 4,096 retained steps. A correction cannot precede its declared edit window.
- The default proof budget covers 256 reachable sets. The maximum is 1,024. Zero disables that search.
  Exhausting a proof budget keeps the reference available. Exceeding the grounding limit stops compilation because there is no exact table.
- The [affine fragment](observations.md#affine-boolean-relations) admits 60 state bits. The [word fragment](observations.md#wrapping-words) admits 64 retained commands.
  The typed join pass admits 64 names per join and up to 64 rules. A rejected specialization can use the full matcher when grounding succeeds.
- A positive [promotion reserve](observations.md#replay-reserve-and-measurement-scope) limits replay work. Its units depend on the method. Neither the reserve nor the illustrative benchmark targets impose a time limit.
- A mixed session supports one append-only finite consumer, one affine law and one word law.
  Quantity ports carry predicate evidence with an explicit kind and sampling order. An arbitrary coupled system needs a separate proof.
- Shared lane subscriptions require a rule-free law. Use a separate monitor for each rule-bearing subscription.
  Reading edits replace dated joint answers. Delayed rules consume the view published on each accepted step. For a revised transition history use authoritative correction.
- Authoritative execution requires one lane, a known initial state, a bounded journal and no external reading bits. In-process checkpoints belong to the same immutable program.
  External side effects, crash recovery, arbitrary user callbacks and the group stepper cannot enter an isolated batch.
- Bounded-error model selection, independent world clocks and distributed delivery remain outside these guarantees.
  Issues `quad-ft5.3` and `quad-h21.3` retain their broader scope.

### Diagnose a refusal

| Diagnostic | Action |
| --- | --- |
| `hidden causal dependency` | Inspect the differing states and input in `quad explain`. Keep the register that changes the projected successor. |
| `predictive=unknown` | Check the proof budget. Keep full state until an exact certificate exists. |
| `persistent` | Inspect the repeatable distinguishing histories. More copies of the same suffix cannot resolve that pair. |
| `insufficient history` | Increase the declared history to the proved bound or retain a live vector. |
| `incompatible quantity kind` | Match the observation, input and port kinds. A common physical dimension alone is insufficient. |
| `coupled cycle` | Remove the same-boundary command dependency. A consumer cannot supply its own evidence. |
| `inconsistent affine evidence` | Correct the reported bit or mark it unknown. The accepted prefix remains unchanged. |

## Implementation and research

The `production` label groups eight epics and 53 stories. Use the tracker to inspect the individual acceptance records.

~~~sh
br list --label production --type epic --status closed
br show quad-mj2.7
br dep tree quad-mj2.7 --max-depth 2
~~~

| Epic | Stories | Production outcome | Research |
|---|---:|---|---|
| `quad-l6p` | 7 | Subscribe to typed observations, follow bindings and lifetimes, and revise dated evidence. | [Observation history](../proto/observations/HISTORY.md), [delivery](../proto/interfaces/DELIVERY.md) |
| `quad-tjz` | 7 | Preserve joint answers across typed ports, feedback and changes of demand. Explain the plan. | [Compositional planning](../proto/plan/COMPOSITION.md) |
| `quad-ydp` | 7 | Evaluate typed joins, counts, retractions, positive recursion and explicit temporal transitions. | [Computational primitives](../proto/plan/RULES.md) |
| `quad-441` | 6 | Verify symbolic and numerical specializations against the observations each reader requests. | [Symbolic and quantitative evaluation](../proto/plan/SYMBOLIC.md) |
| `quad-9vf` | 5 | Answer interval questions, revoke predictions and advance to a certified boundary. | [Temporal semantics](../proto/plan/TIME.md) |
| `quad-pht` | 7 | Derive retention requirements, recover exact detail and choose a valid representation within budget. | [Automatic fidelity](../proto/plan/FIDELITY.md) |
| `quad-vvq` | 7 | Commit causal choices, isolate batches and publish corrections across replay and restore. | [Authority and publication](../proto/plan/AUTHORITY.md) |
| `quad-mj2` | 7 | Compare production policies, verify deterministic workers and decide which features to enable. | [Parallel execution](../proto/plan/PARALLEL.md), [measured costs](../proto/plan/SCALE.md) |

## Verification

~~~sh
make -j6 test
make -j6 precision
make standalone-test
make -j6 asan
make -j6 tsan
bash tests/regress/run.sh build
QUAD_CHECK=1 bash tests/regress/run.sh build
QUAD_LAWS=1 bash tests/regress/run.sh build
~~~

The [build guide](build.md) lists every Make target and the focused measurement commands.
`make test` runs the [production suite](../Makefile) and the research checks.
The production suite includes the C client, CLI examples, comparisons, deliberate corruptions and a short version of every workload.
Use the [measurement instructions](reports/production-performance.md#reproduce-the-comparisons) for full timing runs.
The precision command checks all 65,536 controlled cubics independently in both compilers.

The [standalone test](../tests/standalone.sh) creates an archive from committed HEAD.
It excludes the research sources and build products, builds the production targets and runs the same production tests.
No research executable is present. Run `make production-test` for the current working tree.

Address and undefined behavior sanitizers cover the full test command. ThreadSanitizer covers the production suite.
The [integrated test](../tests/test_acceptance.c) checks rollback after a late native operation failure and a stale forecast.
It compares the complete public view, binding, stocks, signed revisions and hash with fresh replay.
The [worker tests](../tests/test_workers.c) cover failed final partitions and reversed completion order.

The compatibility fixtures came from commit `5ccb0ee`.
The [legacy client](../tests/clients/legacy.c) compiled against each library produced the same values, hashes and 224 snapshot bytes.
The [CLI comparison](../tests/compat.sh) covers ordinary checking, IR output, transfers, propagation and scheduled switches.
The three regression modes each matched 70 rate-kernel and 70 group runs.
Recompile C clients with the current headers. The tests establish source behavior for these clients and do not certify binary compatibility of public structures.

### Recorded results

The clean source archive at `6cbec09` passes 372 C tests with 17,332,560 checks per run.
Apple Clang 21 and GCC 16 passed the production suite. The address, undefined behavior and thread sanitizer builds passed it too.
The full project test and both 65,536-case precision sweeps passed.
The final scale runs reproduced the output, work and storage columns for 166 configurations. The 26 profile comparisons reproduced their deterministic columns.
The timing values depend on host load. See [the performance report](reports/production-performance.md) for the latency and memory limits.

On macOS, build with GCC against the active SDK.

~~~sh
sdk=$(xcrun --show-sdk-path)
make -j6 CC=gcc-16 BUILD=build/gcc16 CFLAGS="-O2 -g -isysroot $sdk -isystem $sdk/usr/include" production-test
~~~
