# Parallel evaluation of independent replicas

[Milestone 7](../../docs/milestones.md#7-scalability-and-production-evaluation) checks lane independence and ordered delivery in `quad-plan`.
The [production worker pool](../../docs/observations.md#parallel-finite-evaluation) shares one clock and combines signed supports before global rules.
Its [combined test](../../docs/observations.md#combined-acceptance-case) covers six policies with one, three and four workers.

```sh
make plan-test
build/quad-plan run proto/plan/examples/coupled.quad proto/plan/examples/coupled.trace --workers 3 --policy composed --verify --quiet
```

## Partition rule

Each lane instantiates the same law. No law reads a different lane. Assign contiguous disjoint ranges of lanes to persistent workers. The proof and compiled tables are immutable. Each worker owns its mutable engine, local demand, input history and choice of representation. The current controller can make different decisions in different partitions.

A [coordinator](parallel.c) rebases lane indices and validates all partitions before releasing any worker. A final contradictory reading cannot cause another partition to advance alone. Each worker then updates a complete lane relation. Connected phenomena, shared witnesses and feedback within that relation stay together.

After a barrier, the coordinator concatenates signed changes in range order. Each local engine already emits changes in lane order. This reconstructs exactly the global order, independent of completion order. The public answers follow by induction over accepted requests. The base case uses the same prior in each lane. Each step restricts the same simultaneous input to disjoint independent factors. The same argument covers subscription changes at a fixed time.

Rules that combine facts from different lanes need another step. The [rule evaluator](relate.c) sums all signed base contributions before doing any join, recursion or delayed advance. A left witness from one worker can match a right witness from another. Evaluating each worker's joins independently would omit these pairs. Delayed rules advance exactly once per accepted step.

The option accepts up to 16 workers with at least one lane each. A single worker uses the original serial engine. Admission, rebasing, ordered delivery and global rule evaluation remain serial. Numerical profiles and authoritative batches use their separate execution contracts. This experiment assumes one caller and sufficient allocation capacity. It does not recover from a worker crash.

## Evidence

The [refusal test](tests/parallel.c) applied all five policies to 131 lanes across two to five workers. All 1,920 accepted revisions matched continuous evaluation and the grounded source laws. A contradictory final lane failed 1,280 times before a successful retry. The verifier checks the joint view, signed changes, ordering, derived rows and, for the fidelity policy, the detailed recoverable state.

The [stream tests](tests/parallel.sh) compared two, three and four workers across six programs. A counted join with one matching pair across the first and last partitions produced one result. Broad demand later produced 4,096 witnesses. The planner tests and parallel stream tests also passed under Clang ThreadSanitizer.

```sh
make -j6 CC=clang BUILD=build/tsan CFLAGS="-O1 -g -fsanitize=thread -fno-omit-frame-pointer" build/tsan/plan-test build/tsan/quad-plan
TSAN_OPTIONS=halt_on_error=1 build/tsan/plan-test
TSAN_OPTIONS=halt_on_error=1 sh proto/plan/tests/parallel.sh build/tsan/quad-plan
TSAN_OPTIONS=halt_on_error=1 sh proto/plan/tests/combined.sh build/tsan/quad-plan
TSAN_OPTIONS=halt_on_error=1 sh proto/plan/tests/scale.sh build/tsan/quad-plan
```

## Combined check

The [integration test](tests/combined.sh) uses a counted join, closure, a delayed pipe and two eligible representations on the coupled port graph. It uses 131 lanes so boundaries cut across uneven partitions. A third projection hides a required input. The compiler rejects it.

Three witnesses on one side and five on the other produce 15 supports. Dropping, restoring and dropping the field again gives −15, +15 and −15 at the same tick. The delayed pipe keeps its previous result across all three revisions. It retracts that result at the next step. With all lanes contributing on both sides, the join gains 17,161 supports.

All 2,460 revisions matched the continuously detailed control. The test uses four policies and one, three and four workers. The automatic policy switches representations. The composed policy partitions the graph. These are alternative implementations of the same joint stream. Neither profile splits an individual lane across threads.
