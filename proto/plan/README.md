# Research planner for observation-driven execution

`build/quad-plan` runs the research experiments. The [production CLI](../../docs/cli.md) is `build/quad`.
Each executable has its own command syntax, supported declarations and defaults.

```sh
make plan
build/quad-plan --help
make plan-demo
```

| Operation | Research planner | Production CLI |
| --- | --- | --- |
| Inspect a program | `quad-plan explain PROGRAM` | `quad explain FILE... [--observe NAMES]` |
| Inspect a counterexample | `quad-plan witness PROGRAM` | `quad explain FILE...` includes available witnesses |
| Read a trace | `quad-plan run PROGRAM [TRACE]` | `quad run FILE... --trace TRACE` |
| Commit choices | `quad-plan commit PROGRAM [JOURNAL]` | `quad run FILE... --commit JOURNAL` |
| Compare costs | `quad-plan bench` or `quad-plan scale` | [Production benchmark targets](../../docs/build.md#measure-production-execution) |
| Finite default | `auto`, one worker | `incremental`, one worker |

## Command syntax

```text
quad-plan explain PROGRAM
quad-plan witness PROGRAM
quad-plan run PROGRAM [TRACE] [--verify] [--quiet | --decisions] [--policy NAME] [--workers N]
quad-plan commit PROGRAM [JOURNAL] [--verify] [--quiet]
quad-plan bench PROGRAM [TRACE]
quad-plan scale PROGRAM [TRACE] [--workers N] [--budget-us N] [--budget-bytes N]
```

Use `-` or omit the trace or journal to read standard input.
`run` accepts `auto`, `continuous`, `incremental`, `deferred` and `composed` for finite programs, subject to admission.
`--decisions` prints planning decisions without tuple rows. `--quiet` suppresses per-request output.
`--verify` checks results against the applicable reference.

The worker count is 1 through 16 with at least one lane per worker. `scale` defaults to four workers.
The two scale budgets count misses against a time in microseconds and a storage size in bytes.
An omitted or zero budget disables that comparison. These flags measure costs. The production [promotion reserve](../../docs/observations.md#replay-reserve-and-measurement-scope) limits replay work.

The planner builds one evaluator from a Quad relation and a set of requested Boolean fields. Each lane is an independent replica of the same law. Each lane receives a command and, optionally, a reading from an external producer. At any settled boundary the reader can change the lanes and fields it requests.

[Results and costs](RESULTS.md) show how the three execution methods compare on ten workloads. [Run a subscription](#run-a-subscription) gives the input grammar.

## Evaluation contracts

The [seven milestones](../../docs/milestones.md) give the research questions, acceptance criteria and decisions. The finite observation profile below uses the embedded research schema.

[Compositional planning](COMPOSITION.md) uses `--policy composed` for connected groups in one replica. It chooses methods separately within a group graph. The benchmark's composed step counts refer to group advances.

[Typed computational primitives](RULES.md) support counted, recursive and delayed queries over the same signed observation stream.

[Symbolic and quantitative plans](SYMBOLIC.md) handle affine laws, wrapping polynomials and typed interval observations outside the finite table profile.

[Temporal observations](TIME.md) derive first-hit windows and revocable advance permissions from a declared speed bound.

[Automatic fidelity](FIDELITY.md) selects packed register projections and verifies restoration of the detailed state.

[Authoritative execution](AUTHORITY.md) uses `commit` to choose a causal successor, isolate a batch and publish signed corrections.

[Parallel evaluation](PARALLEL.md) partitions independent lanes with `--workers N`. Global rules run after the barrier.

[Scaling measurements](SCALE.md) compare the verified methods, worker counts, latency and memory budgets. Run `make scale-bench`.

## Acceptance plan

1. Use the existing front end and exact joint projection to compile ordinary Boolean laws. Derive dependencies, predictive equivalence and recovery bounds from the declared relation. Reject missing transitions and ambiguous query definitions.
2. Implement continuous execution, incremental maintenance and deferred replay behind one signed observation stream. Explain admission and cost decisions. Never discard information needed for a later demand or for validation.
3. Compare every published tuple and transition against an independent continuous evaluator. Include branching, correlation, external readings, inadequate history, invalid evidence and switches under changing demand.
4. Measure the complete plan against fixed strategies on identical traces. Report retained state, recovery work and costs even when selection loses.

The research planner has its own evaluator. Replicas are independent. Coupled coordinates within each replica share one joint relation.

## Compile a plan

From the repository root, run

```sh
make plan
build/quad-plan explain proto/plan/examples/shift.quad
build/quad-plan witness proto/plan/examples/shift.quad
make plan-test
```

The executable embeds [the role declarations](schema.quad). It loads them and the supplied program through the existing Quad front end. After building, run it from any directory.

Laws can use Boolean equality, negation, AND, OR and Boolean set tests. The [port example](examples/ports.quad) connects two phenomena. Use ordinary author-defined instance names. Within each role, names sort lexically, low bit first.

| Declaration | Contract |
|---|---|
| One `#Population` | Independent replicas, 1 through 1,048,576. The history budget counts complete input frames from 0 through 256. |
| One to six `#Register` instances | Pair a current cell with its successor. An omitted initial Boolean allows both values. Initial choices are independent. |
| Zero to three `#Command` instances | Current external input bits. Every state and command must admit a successor. |
| Zero or one `#Reading` | If present, the producer supplies this field of the successor after every step. There is no initial reading. |
| One to six `#Observe` instances | Read these fields together at a boundary. The result is the exact set of feasible tuples. A singleton identifies the actual tuple. |

The [compiler](compile.c) uses [exact joint projection](../interfaces/COMPOSITION.md) to eliminate intermediate cells. Each query and sensor must be a function of current state alone. A step can branch. Private assignments contribute existence, not probability or multiplicity. This profile does not authorize the evaluator to commit one branch.

The compiler refuses partial transitions, unsupported obligations on role records, kernels, model maps and non-Boolean cells. Limits include 60 cells, 128 propagators, eight cells per elimination scope and 255 reachable nonempty state sets.

## What the guarantees mean

The [analysis](analyze.c) computes three different results.

1. It flips each state or command coordinate in turn. A change to the joint successor set or a requested bit gives an exact dependency for that relation. In [correlation](examples/correlation.quad), the command changes only the correlation between two unknowns.
2. Starting with all pairs of states, it follows transitions with equal commands and, when available, equal successor readings. The first layer without conflicting endpoints gives the minimum uniform identification horizon. It tests both full state and the requested tuple. The sets descend. A repeated set with disagreement proves that no such bound exists.
3. Starting from the declared prior, it collects every reachable set of possible states. The planner calls each such set a belief. Each input deterministically advances a belief by relational image and reading restriction. Empty means impossible evidence. Refine a partition by current answer and successor classes for every input until stable. Two beliefs share a class exactly when every future answer and refusal agrees.

The compiler coalesces input symbols only when their transitions agree on every reachable class.

For replay, build a graph of distinct predictive class pairs. Follow the same valid input from both classes. Keep the edge only when the successors still differ. A surviving path of length h witnesses a suffix insufficient for restart. A cycle defeats every finite length. Otherwise the number of rounds removing sources is the minimum sufficient length. A single class needs no history.

A finite replay bound concerns exact sets, even when no actual hidden state is identifiable. Conversely, a reading can distinguish states but still require validation against an earlier prefix. The planner detects this condition by comparing input validity across all reachable classes.

### Inspecting a counterexample

`witness` produces two command histories from the declared initial condition. Append the printed common suffix to each. Each token is the input of one `step`. A length of zero means no steps.

A finite class bound h gives a common suffix of length h−1 that still leaves two distinguishable classes. An infinite bound gives a repeatable cycle. The cycle can exchange the two classes. Repeating it still preserves a difference.

The probe is a common continuation that exposes the difference. The tool replays both histories through the original transition relation to verify the result. For [the guard](examples/guard.quad), even the complete output is constant. One reading still matters because a later packet is legal in only one of the two histories. A constant answer alone does not authorize ignoring input validation.

### Narrowing and widening the request

The planner derives the minimum suffix for each nonempty subset of the declared fields. In the pair graph a node removed in round h has an incoming path of length h−1 and none of length h. A remaining node has arbitrarily long incoming paths. For a particular query take the maximum removal round among pairs with different projected answers. Use zero if none differ and infinity if a distinguishing pair survives.

The deferred reader can answer from that shorter suffix. It keeps the longer class history for later input validation and arbitrary widening. In [the shift example](examples/refine.trace) `latest` needs one step and `oldest` needs three. In [the branching example](examples/narrow.trace) neither marginal requires history. Each always returns both possibilities. Their joint answer needs the most recent command because the command determines whether the two bits agree.

Changing the field set can therefore cost work without advancing the clock. A smaller view does not license deleting history needed for a later, wider request. A second check propagates pairs of unminimized beliefs to verify each field subset on the example programs.

### Validity across eviction

Validate the next frame before evicting the oldest one. Check against the live class when available. Otherwise reconstruct the previous class first. Before the log fills, replay starts at the declared prior.

Once older entries expire, try reachable classes until one accepts the suffix. Such a class exists because the accepted prefix was valid. All successful starts give the same class by the suffix proof. A new reading must be valid there. This induction permits online validation without checking all expired entries again.

With sparse frames, lanes without exceptions in the retained suffix and new frame share one validation. Check each exceptional lane separately. With a packed frame and conditional validity, check all lanes. A plan whose letters are valid independently of prior class needs only a static alphabet check. These decisions use the same minimized relation as execution. Frame counters `checks` and `guard_work` cover conditional input checks and their replay lookups. They do not count structural parsing.

The [checked example](examples/checked.trace) shows why the declared initial state alone is unsafe for replay. After an earlier flip, a retained command zero and reading one can be correct even though the initial state was zero. The reader can validate a running stream. A suffix alone cannot certify an untrusted prefix supplied after a restart.

## Run a subscription

```sh
p=proto/plan/examples
build/quad-plan run "$p/shift.quad" "$p/switch.trace" --verify --quiet
build/quad-plan run "$p/shift.quad" "$p/refine.trace" --verify
build/quad-plan run "$p/correlation.quad" "$p/correlation.trace" --verify
build/quad-plan run "$p/identified.quad" "$p/identified.trace" --policy deferred --verify
printf 'watch 1 7\nstep 0 7=1\nstep 1\n' | build/quad-plan run "$p/ports.quad" --verify
```

The stream starts with no demand. Supply one request per line on standard input or in a trace file. Use `#` for comments.

- `fields latest` projects the query onto that observation. List several names to request them together. `fields *` restores the whole declared tuple.
- `watch none`, `watch all` or `watch 2 7 11` replaces the subscription at the current tick.
- `step 1 2=0 7=0` advances every lane once with command 1 except lanes 2 and 7. An exception lasts for one step.
- With a declared reading, every step supplies a command and the following reading, as in `step 1:0 2=0:1`. The producer supplies evidence for all lanes, including unobserved ones.

Initially the query contains every declared observation. Changing the field set retracts the old tuples and publishes the new ones at the same tick. Column names belong to the key. Repeating an unchanged selection publishes an empty difference.

A command is a decimal number. Bit i specifies the i-th command in `explain`. Lane numbers start at zero. List lanes in strictly increasing order.

Every accepted request increments the revision, even if the view stays equal. Only `step` advances time. A malformed request or impossible reading ends the CLI run with an error before the offending revision.

A frame header gives the tick, evaluation method, decision reason, lookup count, lanes reconstructed, retained payload and changed lanes. Apply `-` and `+` rows together to the previous view. Multiple rows for one lane are joint alternatives. One remaining row identifies the actual requested tuple. Removing all rows drops a lane.

An empty difference does not mean the world stood still. This is a single local session with no network transport.

`--decisions` prints the strategy, retained history depth and counters without the tuple rows. `--quiet` prints only a summary. `--verify` grounds the original IR with the actual propagator network for up to 20 free Boolean cells. It checks the complete projected table. It then advances every lane's uncompressed belief from the beginning and checks every revision, tuple and signed change. This reference shares parsing and role binding. It does not use the optimized projection, minimized classes, planner, replay or dirty set.

## Choosing the work

`--policy auto` is the default. The fixed and composed policies exercise the same interface. A forced deferred run requires a recovery proof and sufficient declared history.

- `continuous` advances the predictive class for every lane.
- `incremental` retains all classes and a bit set. Revisit each lane whose class changed or which had an exception. Include the new exceptions. When the effective default changes, visit all lanes. Every skipped lane kept its previous class under the same effective input, so it remains fixed.
- `deferred` drops the class vector. Keep at most the proved number of input frames. Rebuild only demanded lanes by replaying that suffix. A known prior supplies the initial class before the suffix fills. Conditional readings can require reconstructing additional lanes for validation.

Automatic execution prices a full pass at the lane count and a sparse pass at one unit per bit-set word plus four per candidate. Replay uses the number of demanded lanes and the length and exception counts of the retained frames. The estimates guide selection. The proof determines eligibility. On a broad resubscription, reconstruct all lanes once and keep the result. A promotion after a step includes that step in the suffix, so it must not advance the recovered value a second time.

### Choosing a representation for history

The research compiler groups commands and readings by their effect on every predictive class. A code therefore preserves simultaneous changes, refusals and future behavior. The reader removes exceptions that denote the default class transition. Each retained frame uses the smaller of a sorted exception list and a packed code vector.

The vector uses one, two or four bits per lane. The vector uses the smallest width that represents all distinct effects. This storage choice gives no information lower bound.

On the 1,024-lane shift workload with 128 exceptions per tick, the original sparse representation used 3,120 bytes for three frames. Its peak automatic payload reached 2,224 bytes when the planner switched to live state. Packing brought the log to 432 bytes and kept automatic execution deferred. The measured median on this trace fell from 1.899 to 0.358 µs per revision on Darwin arm64 with Apple Clang 21 at `-O2`. The benchmark excludes parsing and generating the input.

The automatic policy budgets at most the payload of one incremental vector for its additional log. Before dropping an oversized frame it restores any missing state. It waits for a new contiguous suffix before discarding state again. Fixed deferred execution allows a larger exception payload for comparisons. Byte counts cover the live class vector, dirty bits and replay records. They exclude the input, compiled tables, allocator overhead, demanded view, delivery buffers and verification data.

## Initial acceptance checks

The [proof oracle](tests/proofs.c) checks all 65,536 deterministic two-bit updates with one command bit and 81 total branching one-bit relations. It varies the prior with the relation and observes the high bit while requesting the low bit. It follows families of possible sets for uniqueness. For suffix recovery it marks distinguishable prefixes by future responses and pulls disagreements backward. These checks are independent of the planner's pair elimination and partition numbering.

Of 65,617 cases, 37,975 had a finite observer suffix. Among those, 36,477 needed prefix validation because some readings were legal only after particular histories. This count concerns the chosen projections and initial conditions. With sufficient capacity, every finite case runs through two complete windows plus four steps. The test tries a contradictory packet before each valid step when possible. It observed 277,104 refusals with a successful retry and no extra revision.

The [execution test](tests/accept.c) checks 53,760 revisions in nine programs, with changing demand, skipped work, dense edits, wraparound and nonmultiples of 64 lanes. A last-lane contradiction must leave the entire accepted state unchanged. A log overflow must recover old state before eviction and refill a complete window before discarding it again.

## Comparing methods

```sh
make plan-bench
build/quad-plan bench proto/plan/examples/shift.quad proto/plan/examples/switch.trace
```

The benchmark consumes the same trace as `run`. It verifies each admitted method against the independent continuous reference before timing. It rotates method order over seven trials and reports median microseconds per revision. Timed work includes validation, planning, evaluation, replay, changes of demand and a checksum over the published differences. It excludes parsing, initial compilation and engine setup, observation production outside the program, the independent check and printing. Short traces can fall near clock resolution.

`steps` gives the numbers of continuous, incremental and deferred advances. `work` adds class transitions, evidence checks and validation replay lookups. `max_work` is the largest such total in one revision. These counts exclude scheduling, indexing and emission. `peak_state` covers the strategy payload. `peak_engine` additionally includes the engine record, cached view and reserved delivery capacity. Both measure allocations retained at revision boundaries. Neither counts temporary buffers, compiled tables, external input storage or the allocator.

The [workloads](bench.sh) exercise local edits, changing inputs, sparse reads and changes of demand.
On the alternating trace, a policy that chooses the cheapest estimated step costs 2,097,661 units of work.
Continuous evaluation costs 1,048,576. Each short period of sparse demand discards the vector before a broad read needs it again.

The automatic selector retains live state until consecutive estimated savings can pay for one reconstruction at the certified depth. It also stops collecting replay frames when broad demand rules out replay at the current prices. The alternating trace takes 1,048,576 transitions. This heuristic can delay a useful switch. The short `switch.trace` costs 10,251 transitions with this policy and 7,197 with the per-step estimate. The selector still has to collect a complete contiguous suffix after any gap.
