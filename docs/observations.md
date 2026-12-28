# Observations in Quadrilateral

A reader asks for an observation at a settled boundary. Its contract determines what information must survive a change of detail.
A reading supplies evidence. A revision describes a published answer. Revisions can advance at the same simulated time.

Build with `make all`. Run `make production-test` for the C and CLI tests.
Use the [command reference](cli.md) for options and trace syntax.
For authoring, start with [source declarations](#source-declarations), [observation modes](#observation-modes) and [evidence budgets](#evidence-budgets).

For defaults, resource limits and public C headers, see [the production guide](production.md).
Try the [C client](../examples/observer.c) with `make observer-example`. It consumes signed revisions from an editable command history.

## A Boolean observation

```quad
#Flag: #Phenomenon & { active:bool, inverse:bool, law: .inverse == !.active }
flag: #Flag
signal: #Observe & {path:"flag.active"}
opposite: #Observe & {path:"flag.inverse"}
```

```sh
p=tests/data/observe/basic.quad
build/quad check "$p"
build/quad ir "$p"
build/quad run "$p" --observe signal --until 2s --every 1s \
    --set flag.active=true@1s --set flag.active=false@2s
```

The output gives unknown, true and false. The compiler resolves an inherited path once. An observation has a stable name. Use `qo_find` to get its index and `qo_read` to read the settled world. The observation does not change the world hash. Without a selection, the executable prints declared observations. Programs without observations print the public cells. Use `--show` to request cells explicitly.

## Source declarations

The [compiler prelude](../src/front/queries.c) defines these types in package `quad`.
A source instance gives a declaration its public name. For example, `signal: #Observe & {path:"flag.active"}` names the observation `signal`.
If a local type has the same name as a built-in type, use the qualified form, such as `quad.#Observe`.

| Declaration | Fields and meaning |
| --- | --- |
| `#Observe` | `path` identifies a cell, port or subject. `mode` defaults to `"truth"`. Optional `lifetime` names a subject that controls visibility. |
| `#Lifetime` | Optional `when` names a Boolean guard. Without a guard, the host starts and ends the subject. |
| `#Population` | `lanes` counts independent replicas. `history`, `edits` and `proof` set the evidence and analysis budgets. |
| `#Register` | `before` and `after` name Boolean cells. `initial` is a Boolean. Omit it to allow both values. |
| `#Command`, `#Reading` | `path` names a Boolean cell. `source` identifies the evidence producer and defaults to the declaration name. Commands precede a transition. Readings describe its successor. |
| `#Arc`, `#Fact` | An arc names `source` and `target`. A fact links a truth observation named by `field` to an arc in `row`. |
| `#Join`, `#Follow` | `left`, `right` and `result` are arcs. Shared paths constrain a match. `#Follow` matches the left target to the right source. |
| `#Rule`, `#Pipe` | `body` gives the join. `timing` selects `"once"`, `"closure"` or `"next"`. `support` selects `"presence"` or, for immediate results, `"count"`. A pipe names its input in `from`. |
| `#Entail` | A positive `row` in table `from` narrows the Boolean cell at `path` to true. |
| `#Timeline`, `#Crossing` | A timeline declares `low`, `high`, `rate` and optional `history`, `watch` and `ahead`. A crossing names a `level` and, for multiple timelines, a `timeline`. |
| `#Representation`, `#Invariant` | A representation declares `keep` and `cost`. Optional `when` guards its use. Supply `owner` and `model` together for a physical binding. An invariant names a required `field`. |
| `#ScheduleCheck` | `command` selects the mode bit. `keep` and `recorded` specify retained evidence. Optional `modes`, `dwell`, `map0` and `map1` constrain the schedule. |
| `#AffinePlan` | `law` names a Boolean phenomenon with current and successor coordinates. Omit the name when the program has only one phenomenon. |
| `#Word32`, `#Tap`, `#WordPlan` | A recurrence relates `next` to `drive` and tap values. Each tap declares its `offset`. The plan names the `law` and `sites`, with optional `seed` and `history`. |
| `#EvidencePort` | `from` names a quantity predicate of the declared `kind`. `to` names a finite command. The contract requires `timing:"before"` and `rights:"observe"`. |
| `#Authority` | `inputs` and optional `allowed` restrict commands. `reads`, `choose` and `publish` specify the [choice contract](#authority-over-a-successor). `corrections` limits journal edits. |
| `#CommitInput`, `#CommitSwitch` | At successor tick `at`, replace a typed input at `path` with `value` or move an `owner` to the named `model`. |

### Observation modes

| `mode` | What `path` names | Answer |
| --- | --- | --- |
| `"truth"` | Boolean cell | False, true or unknown |
| `"model"` | Phenomenon with models | Name of the active model |
| `"binding"` | Port | The port's current binding |
| `"alive"` | Subject | Existence and lifetime identity |
| `"quanta"` | Quantity cell | Inclusive integer interval at the named `kind`'s scale |
| `"decimal"` | Quantity cell | Decimal enclosure in coherent units |
| `"at_least"` | Quantity cell | Truth of the comparison against a typed `threshold` |
| `"forecast"` | Evolving phenomenon | A tentative kernel prediction and its identity |

All three quantity modes require `kind`. For example, the [quantity program](../tests/data/observe/quantity.quad) declares `kind:"%span"` and `threshold:%span & 1mm`.
A `#Crossing` is a separate observation with its own name. An absent observation differs from a present field whose truth is unknown.

### Evidence budgets

| Owner | Field | Default | Unit and limit |
| --- | --- | ---: | --- |
| `#Population` | `lanes` | 1 | 1 to 1,048,576 replicas |
| `#Population` | `history` | 64 | 0 to 4,096 steps. An authority uses this capacity for journal rows and needs a positive value. |
| `#Population` | `edits` | 0 | Most recent steps open to reading corrections, up to `history` |
| `#Population` | `proof` | 256 | Up to 1,024 reachable state sets. Zero disables the finite recovery search. |
| `#Authority` | `corrections` | Journal capacity | Editable rows, including starts and ends when counting positions. Only commands can change. |
| `#Timeline` | `history` | 64 | 0 to 4,096 records, including scheduler boundaries without measurements |
| `#Timeline` | `ahead` | 0 | Up to 1,000,000 ticks for an authority's forecast. Zero disables that request. |
| `#WordPlan` | `history` | 0 | 0 to 64 commands for exact replay |
| `#WordPlan` | `seed` | 0 | Unsigned 32-bit initial value at site zero |

A recovery horizon answers a different question from an edit window.
Three commands may determine the current answer even when a reader needs more history to validate corrections.
See the [history client](../examples/observer.c) for an editable window and [the reserve calculation](#replay-reserve-and-measurement-scope) for replay cost.

## Atomic application calls

Individual world calls publish at boundaries. A failed settlement can leave an updated base and clock. Use `qw_batch` when a group of calls must publish together. Call it at a settled boundary with a pointer to the current world and a fresh private world from the same constructor.

The host checks the layout and seed before restoring into the private world. It executes the supplied `QwCall` records in order. A command other than a run must name the current valid time. An error discards the private world. The current world keeps its time, bases, logs and callback count. The return status and failed index identify the failure.

On success the host joins both histories and replaces the world pointer. It calls the boundary observer once for the complete nonempty batch. Reacquire pointers into the world. The caller owns the replacement world. The host consumes the private world even on failure. The API assumes one writer and no concurrent readers. It provides in-process isolation and cannot undo external effects.

### Native effects

A kernel opts into batches with `QK_ISOLATED`. This contract covers creation, prediction, evaluation, save, restore and destruction. These callbacks must have no effects outside private world state. The host cannot verify arbitrary C side effects. A stateful kernel must provide a read-only save and a matching restore. Its snapshot includes every private value that can affect later decisions. A failed save or restore aborts the batch.

Map kernels and table operations must also be stateless. Unregistered network callbacks and the group stepper are ineligible. The supplied room, conduction, rate and heat operations declare their applicable contracts. Only the public boundary observer may deliver an external notification after publication. Durable delivery and process failures require a separate protocol.

## Subscriptions

Use `--changes` to print a signed frame at each requested sample. The first frame is a snapshot. Each later frame gives the previous revision, the current revision and the valid tick. The CLI emits removals before insertions for a field. Even an empty frame advances the revision. A change of demand can produce a revision without advancing the clock.

For the same operation in C, create a `QoStream` with `qo_subscribe` and a distinct nonzero ID. Pass a Boolean array indexed by `qo_find` to `qo_sample`. A null selection requests all fields. The stream retains the requested number of frames. Apply a frame to a separate `QoReplica` with `qo_apply`. The replica validates the complete packet before changing any value. Inspect its published answers with `qo_at`. Free the stream with `qo_unsubscribe` and the replica with `qo_release` before releasing the IR.

## Bindings and lifetimes

A Boolean observation follows aliases, connected ports and the active model. A path explicitly under an inactive model has no published value. Use `mode:"model"` with a phenomenon name or `mode:"binding"` with a port path to observe structure itself. These changes can occur without a base write.

An instance of `#Lifetime` declares a named subject. The optional `when` field names a Boolean guard. Without a guard, the application uses `qw_start` and `qw_end`. Use `mode:"alive"` to observe its existence. Set `lifetime` on a field observation to withdraw it when the subject ends. A live instance carries a lifetime number within its world lineage. A restart changes that number even if the value stays the same. World snapshots with instances preserve those numbers. The reader accepts snapshots without lifetime numbers. A restore starts a distinct publication lineage.

See [the lifecycle example](../tests/data/observe/lifetime.quad).

### Catching up

Use `qo_follow` with the reader’s current replica. Apply its returned frame before the next call. A null result means the reader is current. If the next revision remains in the ring, the reader receives it. A gap returns a replacement snapshot of the last published answers. A successful world restore changes `qw_lineage` even if the epoch and clock repeat. The next sample publishes a snapshot. A private batch continues the same public lineage. Delivery identifiers do not affect the authoritative world hash.

### Locality

`quad ir` lists the possible inputs to each observation. The compiler follows narrowing edges backward, including every model behind a dynamic port. The stream checks cell changes since its last accepted sample. A structural change invalidates affected bindings. A kernel or operation with incomplete dependency information requires a fresh read. Logging and discarding the base log do not affect the result.

`--changes` reports actual field reads and invalidations separately. These counts exclude solver work and dependency tests. In the independent two-component test, 256 edits caused 256 reads. A full scan required 512. Another 256 unchanged samples required no reads.

## Quantity resolution

An observation of a quantity declares its physical `kind` and one of three modes. `quanta` reports inclusive integer bounds at the kind's scale. `decimal` reports a decimal enclosure in coherent units. `at_least` compares with a typed point of that kind and returns true, false or unknown. The reader compares a fixed field with its exact quanta before decimal rounding.

The [quantity example](../tests/data/observe/quantity.quad) asks for all three answers. The CLI accepts a point or an ordered interval in coherent units. For example, `--set meter.x=-0.004..0.005@1s` supplies an interval from minus four to five millimeters. A fraction of a quantum fails the input check. The C API carries the kind and scale with each interval.

### Operations and exact observations

For an operation that supplies an observed answer, the compiler retains the laws. The runtime audits the operation after settlement. It compares enclosure first and then the requested projection. A direct threshold or whole-quantum reader can accept a wider decimal interval that preserves its answer. An indirect reader requires the full range. See `quad ir` for the reason and `qw_observation_audit` for the latest outcome.

Normal execution publishes the law answer, even if the audit fails. `--check-kernels` reports a failed promise. `--laws` bypasses the candidate. These checks establish agreement for this boundary. They do not authorize replacing the law on later inputs. Operations outside the dependency closure keep their existing behavior.

## Serial controls

Run `make serial-bench`. The [generator](../tools/observer_bench.c) creates ordinary source for independent and connected Boolean fields. It compares incremental delivery with a full scan of the same compiled handles. Use `--scan` on `quad run` to force that control. A negative test changes an expected answer and must fail.

Each workload has 128 revisions. Two untimed passes check world hashes and every replica against an independent truth function. Five trials alternate method order. The [serial measurements](reports/production-serial.csv) report the median trial with compilation and world setup separate. Stepping includes input validation and propagation. Sampling includes dependency checks and frame creation. Delivery includes validating a signed replica and consuming the ordered changes. The latency percentiles span all five trials. Stream bytes include the stream, its cached view and two retained frames. They exclude the world, compiler, second replica and allocator.

On the Apple M3 with Clang 21 and `-O2`, changing one of 512 independent fields reduced reads from 65,536 to 639. The mean fell from 10.43 to 9.49 microseconds per revision. For 64 clustered edits on 512 connected pairs, the scan took 279.66 microseconds and incremental evaluation took 284.43. The extra checks can outweigh the saved reads. A clean build without research sources reproduced all 24 combinations on work, reads, output counts and storage.

## Finite evidence

[The history example](../tests/data/observe/history.quad) pairs each register's current and successor paths. The initial truth domains specify the possible starting states, called the prior. Each command applies to the state before the transition. Each reading reports the successor's current field. An observation asks for an answer. It cannot provide evidence for itself.

Use `quad ir` to inspect signal positions and sources. The compiler assigns bits in name order within each role. The finite profile admits up to six registers, three command bits and three readings. A population sets its independent lane count and its history and edit capacities in steps.

In C, `qp_history_new` creates a bounded log for the compiled relation. `qp_append` accepts a simultaneous input with sorted, distinct lane overrides. Each signal has a value and a mask of known bits. Bits outside the mask must be zero. A zero mask means absent evidence. The log preserves gaps in valid time and raw evidence through sparse or packed storage. It checks shape and ordering. Admissibility requires evaluating the relation.

Use `qp_event` for a retained step or `qp_between` for a valid-time range. Step numbers start at one. A query that crosses an expired prefix returns `QW_ETIME`. Free the log before the program.

## Exact finite queries

```sh
p=tests/data/observe/joint.quad
build/quad run "$p" --joint --input 0
build/quad run "$p" --joint --from '*' --to 3
build/quad run tests/data/observe/impossible.quad --joint
```

`--joint` selects the complete matching transitions before projecting. The default predecessor set is the declared prior. Use a decimal state or `*` for all states. `--input COMMAND[:READING]` accepts a decimal value, `?` for an omission or `value/knownMask` for partial evidence. The output gives a row count and hexadecimal masks of complete predecessor, command, successor and answer tuples. It also prints each possible answer. The C API is `qp_project`.

The compiler follows connected Boolean laws and preserves shared cell identity. It narrows each small constraint and branches on remaining alternatives. It hides private alternatives only after finding a witness for the entire public row. An inconsistent relation has zero rows. A settled network alone need not have a witness.

The finite compiler admits six output bits, 192 local Boolean variables, 512 factors and 1,048,576 search nodes. A limit or unsupported law gives a diagnostic. Each query and reading in this profile must depend only on the current registers. A terminal state requires direct register projections.

## Joint subscriptions

Use `quad run FILE --trace TRACE --verify`. A dash reads standard input. A trace starts with all fields and no selected lanes.

```text
watch 0
step 0
step 1
fields left
fields *
watch none
```

Try this trace with [the correlation program](../tests/data/observe/joint.quad). Tuple masks of 9 and 6 distinguish equal pairs from opposite pairs. Each individual field remains unknown. The verifier reconstructs the selected view from signed rows.

Use `watch all`, `watch none` or a strictly increasing list of zero-based lane numbers after `watch`. A step supplies a default packet followed by sorted exceptions such as `130=1:0`. A step advances one tick unless an explicit successor time precedes the packet, as in `step @5 0:?`. Prefix a step with `try` to continue after contradictory evidence. Every lane must accept the command before any lane advances.

The [history client](../examples/observer.c) uses `qp_open`, `qp_select` and `qp_advance`. `qp_apply` validates the ordered changes against a separate replica. Each successful call replaces the previous borrowed frame. The IR outlives monitors and readers. A monitor evaluates possible histories and has no authority to choose a physical successor.

### Edits to past evidence

Set `edits` on the population to allow corrections to the most recent steps. It cannot exceed `history`. Use `correct STEP LANE READING` or `qp_correct`. A question mark withdraws a reading. A correction leaves the original commands and world clock alone. It publishes signed replacements at the affected valid times for the selected projection, followed by the current view change.

The monitor advances a prefix checkpoint before expiring a frame. It replays all intervening evidence from that checkpoint. A contradiction in a later reading rejects the entire edit. `qp_recall` returns the possible states at a retained step. A query outside the editable or retained window gives an explicit time error.

## What a recovery proof means

`quad ir` reports identification horizons from any possible start. A common command moves two paths. A reading removes pairs whose reports differ. Identification of the state requires agreement of the whole endpoint. A narrower question needs agreement only on its answers. A repeated ambiguity refutes a finite bound.

Replay has a separate guarantee. Enumerate the possible sets of states after every legal prefix, including omitted packets. Merge sets only when all future observations and refusals agree. Then follow pairs under common complete packets. Removing pairs without predecessors gives the least suffix length for each field projection, the entire possible set and predictive behavior. An incoming cycle permits arbitrarily long ambiguous suffixes.

`QP_PERSISTENT` means that ambiguity can last indefinitely. `QP_UNKNOWN` means no proof. The `proof` field limits the number of reachable sets. Zero disables inference. The compiler also bounds partition work and graph size. The direct evaluator remains available. Inspect `QiRelation.recovery` in C. The witness gives two prefixes, a common suffix and a distinguishing continuation. The common word can repeat in a persistence witness.

### Execution policies

`qp_open` uses continuous evaluation. Pass `QpOptions` to `qp_open_with` or use `--policy` on a CLI trace. The [finite policies](cli.md#evaluation-policies) are `continuous`, `incremental`, `deferred`, `composed`, `fidelity` and `auto`. A finite CLI trace uses incremental evaluation by default. Replay and model selection require an explicit policy. Use `--verify` to check ordered changes and corrected answers against the continuous evaluator and a separate replica.

A stable lane can skip a repeated input if it previously kept the same state set. Deferred evaluation drops the live vector. Before the first full window, it uses the actual prior. Later it tries reachable prefixes until one accepts the complete suffix. The certificate proves agreement on future answers and refusals for every successful start. Current projections can use a shorter bound. A request for the detailed state from `qp_state` can still return `QW_EINAPPLICABLE` when the retained histories disagree.

A missing packet can break the suffix guarantee. The evaluator restores live state before evicting the necessary evidence. It can resume replay after a full window of complete packets. Every reading must pass validation before eviction. `qp_storage` reports live, evidence, validation, selected view and delivery storage separately.

### Checkpoints

Use `mark` and `restore` on a trace. A checkpoint belongs to one immutable program and subscription. It stores the selection, retained packets and any necessary validation state. A restore replaces the published view against its current revision, advances the lineage and can move valid time backward. Apply the returned frame once to each replica. The checkpoint remains reusable. These are in-memory checkpoints.

`qp_retention` reports the predictive horizon and editable window. With complete packets, a suffix needs both the replay depth and the editable window to reconstruct the state before the earliest edit. Omissions may require a longer prefix. For editable histories the implementation always keeps a validation checkpoint immediately before the retained log. The saved copy reconstructs the current vector from that checkpoint. An append-only deferred checkpoint needs no live vector. Use `qp_checkpoint_bytes` to measure both cases.

## Connected finite components

The compiler tests the effect of each register and command in every context. For each requested field, `qp_required` follows the dependency closure through the old register paths. It keeps simultaneous feedback together. Each producer groups states that lead to the same consumer update in every context. `qp_distinguish` returns the command and other register values that defeat a proposed merge. `quad ir` reports unused registers, group members, dependencies and message counts.

The proof belongs to one immutable IR and one port graph. A runtime-dependent model binding cannot enter this static cut. The scalar subscription follows its active binding and invalidates the old observation. Changing a finite law or static connection requires recompilation. A shared branch, uncertain initial domain, partial law or external reading keeps joint evaluation.

Use `--policy composed` to execute the groups. They read the same old boundary and build a private successor before publication. The fallback to joint evaluation covers shared branches, external readings, editable prefixes and unknown seeds. An omitted command can introduce uncertainty on a later step. The evaluator then restores the retained coordinates and continues with a joint set.

The composed policy keeps a persistent group and its suppliers live. A group with a proved recovery depth may defer work for sparse demand. A promotion reconstructs the old values of missing groups in one replay per lane before processing the new command. Each live group compares its input and parent message classes with the previous step. Equal inputs permit reuse. The CLI reports group counts, work, restorations and promoted lanes.

The [coupled trace](../tests/data/observe/coupled.trace) uses all three methods together. Its 20,490 signed lane changes match whole-state evaluation. On this trace the mixed policy used 73,752 lookups against 122,880 for continuous group updates. The whole-state table used 40,960 transitions. These operations have different costs.

### Shared subscriptions

`qp_family_open` creates one monitor for several subscribers. Use increasing identities when registering readers with `qp_family_select`. A reader can change lanes or fields under its own identity. A selection updates just that reader. A family advance delivers a separate revision to each reader. Withdraw all lanes and consume the removal frame before detaching a reader. The family rejects any retired identity. Use separate monitors for rule-bearing programs.

Run `QUAD_MEASURE_SHARED=1 build/test observe_family` for the comparison. Two stationary readers requested 2,048 lane answers across 128 steps. They required 1,024 distinct lane reads. Shared replay used 4,048 transition lookups against 8,096 independently. Moving the readers apart and together required 1,408 distinct reads and 6,736 lookups against 8,576 independently. Selection changes count toward work. Sharing retains a union view and separate delivery buffers. Inspect the reported peak bytes at revision boundaries alongside work. Sharing can use more space.

## Explain a plan

```sh
build/quad explain tests/data/observe/shift.quad --observe latest
build/quad explain tests/data/observe/coupled.quad
```

Use `qp_explain` to obtain the same text from C. A request for the latest value needs only `unit.c`. A complete suffix of length one answers that request. Widening to the oldest value requires three steps. The counterexample for predictive replay includes two legal prefixes, a two-step common suffix and a distinguishing continuation. A zero result mask indicates a rejected continuation. A repeatable word returns to the same pair of alternatives, possibly in reverse order.

Proofs depend on the declared relation and allowed evidence. Pricing depends on demand and the execution policy. Inspect the policy and reason in the trace for the runtime decision.

## Typed relations

The [fact declarations](../tests/data/observe/facts.quad) map named truth observations to rows with two text fields. Use `#Fact` with a `field` and a `row` of type `#Arc`. Participant names sort lexically. Repeated names have the same key, including through inherited types. Only an observed true value contributes support. An absent, false or unknown field cannot assert a fact.

Read the base table with `qo_support(replica, QREL_BASE, qrel_key(ir->relations, source, target))`. The frame reports signed changes under `relations`. The CLI prints these with `--changes`. Support counts belong to the subscriber. The compiled feature structures stay immutable.

### Typed joins

In [the join example](../tests/data/observe/joins.quad), the same facts answer two questions. A path shares the endpoint of the left row with the start of the right. Peers share an endpoint. The output fields select the projected result. `#Follow` supplies the path pattern. A different subtype of `#Join` can express other identifications.

The compiler unifies ground triples against the declared pattern. It evaluates inherited guards over fixed counts, integer constants and checked sums, differences and products. A false guard leaves zero matches. An unresolved expression or unsupported operator fails compilation. Use `qrel_find` to look up a result table and `qrel_key` to look up a row. The base table has the name `facts`.

### Counts and retractions

An immediate join declares `timing:"once"` and `support:"count"` or `support:"presence"`. With two witnesses a counted result has value two and a distinct result has value one. Only the final removal retracts membership. Simultaneous changes to both operands include their cross term. Counts use nonnegative signed 64-bit integers. A negative result or overflow rejects the complete request.

A C caller can use `qrel_new` and `qrel_revise` to supply base edits directly. The same declaration runs on a scalar subscription or a joint monitor. A lane contributes only if every selected tuple makes the fact true. Read the result with `qp_support` or consume the signed rows from the frame. See [the population example](../tests/data/observe/counts.quad).

### Positive closure

A rule with `timing:"closure"` starts with its input and repeatedly joins its current results with that input. It exposes membership. Counting unrestricted recursive proofs could diverge. Deletions mark affected proofs, discard circular support and insert rows that still have a finite proof. Only the final membership changes become public. The frame reports compatibility probes, invalidated rows and rederived rows.

The exhaustive test compares every ordered pair of three-node graphs with an independent transitive closure. It also checks the signed changes. Deleting an edge into a self-loop leaves an unrelated loop untouched.

### Same-boundary and delayed results

A `#Pipe` reads another rule's membership by name. The compiler orders same-boundary inputs and rejects cycles without a legal delay. Use `timing:"next"` and `support:"presence"` for a join of the previous output with the previous input. The first transition uses the identity relation. A selection edit at a fixed time cannot advance the delayed output. An explicit advance of `qrel_revise` does so once. Joint checkpoints retain the preceding result for each delayed rule.

The name `quad.#Pipe` always denotes the built-in declaration. A file that defines its own `#Pipe` keeps its type. See [the pipeline example](../tests/data/observe/counts.quad).

### Positive feedback

Use `#Entail` to let a base or positive membership row narrow a world Boolean to true. [The feedback program](../tests/data/observe/feedback-rule.quad) derives a path, narrows a cell and supplies another path through a law. A retraction starts a new epoch and removes the unsupported cycle. The rule reads every entailed input independent of subscriber demand. The runtime keeps the compiled program alive while the network needs it.

The compiler rejects delayed and counted feedback, unknown targets and feedback into a static finite projection. A propagation budget stop cannot authorize a complete frame.

### Checked join indexes

A pure equality join over N names with a two-field projection has exactly N³ matching triples. The compiler checks inclusion and that cardinality against the typed match table before using the index. A residual guard or extra restriction can invalidate the shape. Such a program still runs through its complete matcher.

`qrel_method` selects automatic, scan or indexed updates. The automatic policy compares the number of affected terms with a full traversal. `qrel_point` evaluates one immediate output from a supplied input bag. `qrel_index_bytes` measures the three indexes. The compiler admits up to 64 names in a join and checks at most 1,048,576 candidate triples per rule.

Run `QUAD_MEASURE_JOIN=1 build/test relation_index` to repeat the 32-name check.
On the test host, an Apple M3, compilation with index construction takes 17.98 milliseconds. The indexes use 405,516 bytes.
The sparse trace includes a dense initial load. Over 128 updates, automatic selection averages 6.11 µs per update. Scanning averages 37.67 µs.

Dense replacement averages 32.63 µs with scanning and 133.29 µs with forced indexing.
A single requested row takes 0.49 to 0.51 µs in these runs.
These times exclude generating the edits, verification and external delivery.

## Forecasts

Declare `mode:"forecast"` with the path of an evolving producer. Compile [the forecast declaration](../tests/data/observe/prediction.quad) with [the tank](../examples/tank.quad). The CLI previews a selected forecast at each settled sample. From C call `qw_preview` explicitly. It does not move the clock. `qw_forecast` returns the earliest active attachment's tentative prediction, issue time, revision, lineage and assumption count. `qw_assumption` resolves the cell and allowed range.

```sh
build/quad run examples/tank.quad tests/data/observe/prediction.quad --changes --until 2s --every 1s
```

A renewal at the same tick retracts the previous identity. Before relying on a prediction, check `qw_forecast_valid`. A horizon or event alone cannot identify a revision. An invalidated prediction is absent until the next preview.

## Continuous interval questions

A `#Timeline` declares a scalar interval and an absolute speed bound in quanta per world tick. A `#Crossing` asks whether a path reaches or exceeds a level. Name the timeline explicitly if the program has more than one. Use `qt_predict` and `qt_event` from C or supply `predict END [LOW HIGH]` on a trace. Answers distinguish inconsistent evidence, an excluded hit, a possible hit and a forced hit.

The [clock example](../tests/data/observe/clock.quad) admits a path from zero to ten and back to zero in twenty ticks. Both endpoints are below ten. A first hit is possible only at tick ten. The forecast reports a starting tick and two offsets as fractions of a tick. Its endpoint condition can narrow the forecast. It cannot authorize a skip. See the [first-hit proof](../proto/plan/TIME.md#first-hit-proof).

### Assumptions and interruptions

`input T RATE` announces a speed change at tick T. A second announcement for the same time replaces the first. A prediction stops at the first scheduled input. An endpoint condition beyond it needs a new segment. The input withdraws the outstanding prediction before a client can use it. `advance REVISION TIME` requires the current permission. `clock NAME` selects a different timeline.

Set `watch` on a timeline to the name of an observation on which its forecast depends. Changes of that reading, its dependencies or its applicable binding invalidate the forecast. Independent forecasts remain valid. Use `qt_announce`, `qt_valid` and `qt_advance` in the C API. Up to 64 scheduled rate changes fit on one timeline.

### The conservative advance bound

`qt_limit` returns the earliest applicable limit and its producer or observation. It considers a requested horizon, kernel events, scheduled inputs and every unresolved crossing. The same calculation limits the actual world scheduler. `qt_advance` checks the active permission before changing any state. `qw_run` can reach an earlier certified boundary and then report that the next step needs evidence.

`sample T LOW HIGH` supplies observed endpoint evidence instead of a permission to skip. It can reveal a past interior event. An unresolved hit prevents a later skip. A sample cannot span a pending input. Run [the worked trace](../tests/data/observe/clock.trace) with `build/quad run tests/data/observe/clock.quad --trace tests/data/observe/clock.trace --verify`. At tick four, the scheduled speed permits a first hit after 10/3 ticks. Tick seven is safe and tick eight requires more evidence.

### Correcting and sealing intervals

A timeline keeps a bounded suffix of endpoint evidence and a compacted summary before that suffix. Each record retains its movement budget, time and optional measurement. The prefix records the feasible range, the least endpoint compatible with an earlier hit and whether every path already hit. Inspect records with `qt_records` and `qt_record`. A scheduler boundary counts as a record even without an external reading.

Use `correct INDEX LOW HIGH` to replace a reading, or `correct INDEX ?` to withdraw it. Indices start at one. The evaluator privately replays the suffix before accepting the edit. Impossible evidence or an expired record leaves the public state unchanged. `seal` closes the current interval against further edits. It succeeds only when every level has a forced or excluded answer. A possible hit prevents sealing.

World snapshots include rates, scheduled inputs, evidence, prefix summaries and seals. Restore revokes prior forecast permissions. The state hash includes this evidence and excludes tentative permissions. The supported speed range is zero through one million quanta per tick. The compiler and runtime enforce bounded integer arithmetic. Use a fresh prediction after a restore.

## Authority over a successor

A declaration of `#Authority` must specify `reads:"state"`, `choose:"successor"` and `publish:"batch"`. Use `inputs:"all"` or `inputs:"set"` with a positive command mask called `allowed`. The environment supplies the current command before the evaluator chooses. The authority requires one lane, a known initial state, positive journal capacity and no external `#Reading`.
For `inputs:"set"`, bit `i` of `allowed` permits the complete command numbered `i`.
For example, `allowed:5` admits commands 0 and 2 when the law has two command bits.

Inspect the [causal choice](../tests/data/observe/authority.quad) and the [future guess](../tests/data/observe/guess.quad) with `quad explain`. The first program can stay within a set of states that always admit a successor. The second can answer any given finite sequence offline. It cannot commit a first choice that survives both possible next commands. The compiler reports the defeating command and removal round. The C API offers `qa_strategy` and `qa_choose` in `quad/authority.h`.

### Publish a chosen history

Use `quad run FILE --commit TRACE --verify` for a declared authority. A `batch` contains one or more `start`, decimal command or `end` entries. A suffix such as `1:3` requires the chosen successor to be state 3. It tests a postcondition. The assertion cannot choose among legal rows. Prefix an attempted batch with `try` to continue after a semantic refusal.

```text
batch start 1 0
try batch 0 1 0:3
batch 0 1 0:2
```

`qa_open` starts an isolated session with a dormant instance. `qa_commit` requires the current public revision. It installs the predecessor, command and successor in one private epoch, advances the world and exposes the chosen successor as the new current state. The journal records accepted choices. A failed batch leaves the entire public world and journal unchanged. Use `qa_verify` to compare with deterministic replay. The ordinary `--joint` query returns all legal choices.

### Authoritative checkpoints

`qa_mark` saves a world snapshot and the accepted journal. A mark has no public revision. `qa_restore` publishes a new revision with signed withdrawals and replacements. The journal retains complete lifetimes even when both endpoint views are empty. New starts receive increasing identities across restores. A failed batch consumes no identity.

A `QaReader` applies the signed changes in position order. It checks the parent revision, every withdrawal, the selected transitions, the clock and the last live row before replacing its journal. Use `qa_replica_log` to read its copy. Run a commit trace with `--verify` to check both this replica and fresh world replay.

### Replacing a command

`correct POSITION COMMAND` replaces one step. Journal positions start at one and include starts and ends. Set `corrections` on the authority to bound the editable suffix in rows. The default equals the journal capacity. The session replays the declared inputs and the original start identities. It derives every successor again and checks all later assertions. A stale parent, an expired position or a failing assertion cancels the edit. The saved checkpoint remains available.

### Atomic derived results

The [combined authority fixture](../tests/data/observe/transaction.quad) ties a joint choice to recursive and delayed rules and a watched timeline. Run `build/quad run tests/data/observe/transaction.quad --commit tests/data/observe/transaction.trace --verify`. The `ahead` field requests a forecast after each accepted command in an active lifetime.

A session privately stages the actual state, command history, observations, forecast and derived rows before checking the postcondition. The published `QaFrame` contains the ordered journal changes, live tuple change and signed observation and rule frames. Its reader checks them before accepting the revision. `qa_evidence` exposes the current command log. `qa_observations` gives the replica's settled answers. Corrections recompute every dependent answer. Restoring a checkpoint replaces the delayed state without taking another temporal step. A renewed forecast has a fresh identity even at the same tick.

## Exact fidelity

Declare an explicit `#Representation` for each storage choice. The `keep` list names registers separated by spaces. Use `*` for the required full representation and `-` for no registers. A positive `cost` ranks choices. A `when` guard names a truth field available in that representation. Use `#Invariant` to name an observation that must remain constant on every admitted step.

The [example](../tests/data/observe/fidelity.quad) includes a hidden input to the proposed reduced transition, a missing invariant and a persistent ambiguity. Inspect the reasons with `quad explain`. A valid projection has one projected successor per code and command. Recovery of the original state also requires that no two distinct endpoints have the same code after a common suffix. Test a projection through `qp_certify` in `quad/fidelity.h`. This certificate concerns representations of a single physical law.

### Changes of law

`#ScheduleCheck` asks a separate question. One named command bit selects between two physical laws. `modes` is a bit mask of allowed modes. `recorded` states whether the reader knows the mode. The reader knows all other command bits.

A minimum `dwell` of one to eight counts physical steps. `map0` and `map1` optionally list the new state of each old state on entry. A map takes no time. A clipped history can start at any phase of a permitted run.

In [the routing example](../tests/data/observe/regimes.quad), either mode alone erases the initial state in two steps. Alternation preserves a difference forever. A dwell of two raises the clipped-window bound to three. A bit swap on entry can also change the bound. `qp_schedule_image` checks an actual window and returns the entire feasible set. Only a singleton permits exact reconstruction. The default selector uses the unrestricted proof. A hypothetical schedule check alone never authorizes eviction.

### Real model changes

```sh
p=tests/data/observe/models
build/quad run "$p.quad" --trace "$p.trace" --policy fidelity --verify
```

[This program](../tests/data/observe/models.quad) binds each representation to an owner and a model. Each model realizes the retained registers as unconstrained Boolean cells under their register names. The full representation must be the initial model. One physical owner represents one lane. The law supplies the transition table. The model supplies the active storage and public binding. The packed plan has no dormant copy of discarded register values.

The runtime stages a private world, calls the declared map through the normal model switch, checks totals by stock kind and releases outgoing Boolean bases. After a change, the old cells have the full Boolean domain. `native.transfer` moves one dimensionless scale-zero stock named `amount`. `native.project` moves no stock. Custom maps need the same isolation contract. A refused map cannot release the authoritative state.

Use `qp_switch` at a fixed tick or `switch NAME` on a trace. Inspect `qp_world` and `qp_active` after success. The borrowed world pointer can change. The owner identity and clock stay stable across the switch. Switching requires complete commands and a proof for the requested fields. Counterfactual joint analysis remains available for omitted inputs.

### Automatic selection

With declared representations, request `--policy auto` or `QP_AUTO`. The selector ranks eligible choices by declared cost, then by retained width.
With `--policy auto` or `--policy fidelity`, `--promotion-budget N` limits future recovery work in table visits and writes.
The upper bound is lanes times (one plus recovery depth times the size of the detailed state space).
The CLI requires a positive integer. Omit the option for no explicit limit. In C, set `QpOptions.promotion_limit` to zero for the same behavior. A guard must be observable and true. If the next step would violate it, the selector retries at full detail.
Missing commands force a virtual plan back to the joint relation. A physical owner requires complete commands and rejects the incomplete step.
A failed switch preserves the old world. See [ADR 0031](adr/0031-exact-model-selection.md).

Run `QUAD_MEASURE_FIDELITY=1 build/test test_fidelity_cost` for a comparison on 1,024 lanes.
Each run alternates requests over 192 commands. The sparse case changes one lane in each command. The dense case changes 512.
The test compares every recovered state and signed answer after every revision. The table gives one run on Apple M3 with Clang 21 and `-O2`.

| Edits | Policy | Narrow live bytes | Peak retained bytes | Visits and writes | Mean µs per revision | Worst promotion µs |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Sparse | Continuous | 8192 | 9056 | 196608 | 1.37 | n/a |
| Sparse | Fixed packed | 664 | 1528 | 196608 | 5.00 | n/a |
| Sparse | Automatic | 280 | 1528 | 359871 | 9.89 | 31.75 |
| Dense | Continuous | 8192 | 9800 | 196608 | 3.07 | n/a |
| Dense | Fixed packed | 664 | 2272 | 196608 | 6.64 | n/a |
| Dense | Automatic | 280 | 2272 | 5739520 | 18.80 | 61.46 |

Each automatic trace has 96 promotions. The two packed models and evidence together peak at 1,256 and 2,000 bytes during switches.
Retained bytes include the monitor, history and delivery buffers. They exclude the immutable law, allocator overhead and verifier. This fixture uses no physical world.
The conversion reuses adjacent identical histories. Dense edits defeat that reuse. Frequent switching saves steady memory here and loses time.

## Affine Boolean relations

```sh
p=tests/data/observe/chain
build/quad explain "$p.quad"
build/quad run "$p.quad" --trace "$p.trace" --verify
```

An affine law combines bits by exclusive OR, possibly with a constant. Declare `run: #AffinePlan & {law:"unit"}`.
The name is optional with one phenomenon. Its consecutive Boolean fields `x0` through `xN` and `y0` through `yN` describe the current and successor states.
The scalar `command` enters the step. The fields `reading` and `target` must depend only on the current state.

The compiler checks each projected truth table against an affine equation. It preserves the original propagators.
It accepts up to 60 bits and 256 equations with ten gates and ten cells per equation.
A shared temporary, nonlinear equation, physical port, kernel or guard that restricts the input stops certification.
Output choices can be correlated. Each independent choice changes an entire vector.

Use `read 0` at the current boundary or `step 1:0` to advance with command one and then observe zero.
Either bit can be `?`. The observer starts with every possible state. A conflicting reading leaves its revision unchanged.
In [quad/symbolic.h](../include/quad/symbolic.h), call `qx_begin`, `qx_update`, then `qx_target`. The full state is `point` when `diff.n` is zero.
Use `qx_contains` to check membership. A horizon from `qx_horizon` assumes the specified inputs at every boundary.
The runtime checks actual omissions separately.

The [32-bit chain](../tests/data/observe/chain.quad) needs 16 steps for its target and 31 for full recovery with complete evidence.
The 32 requests visit 560 prior points or generators. The belief takes 520 bytes on the test host.
This count excludes the immutable law and the optional verifier. A known state takes four bytes.
Verification eliminates prior states and choices in a separate system of equations.
The C tests also compare all reachable beliefs in a two-bit family and all 81,920 horizon decisions with enumeration.
See [the derivation](../proto/observations/AFFINE.md).

## Wrapping words

```sh
p=tests/data/observe/ring
build/quad explain "$p.quad"
build/quad run "$p.quad" --trace "$p.trace" --verify
```

A [word program](../tests/data/observe/ring.quad) declares an inherited equality on `#Word32` and names the instance in a `#WordPlan`.
Site i starts at seed plus i. A `#Tap` reads a site at offset -2 through +2 on the previous ring.
The current command `step A B` supplies drive A times (i+1) plus B. Values and operations wrap modulo 2³².
A command and seed must fit an unsigned word. The ring has 3 to 1,048,576 sites.
The compiler supports at most 64 polynomial terms, exponent 15 per variable, expression depth 48 and 512 instructions.
See [ADR 0032](adr/0032-explicit-word-recurrences.md).

Use `watch 0`, `watch total`, `watch all` or `watch none` at the current tick. A step preserves that selection.
In [quad/word.h](../include/quad/word.h), open a session with `qx_open`. Pass a `QxRequest` to `qx_request`.
The resulting `QxFrame` borrows any vector until the next successful request. Inspect the world clock through `qx_world`.
Call `qx_close` before freeing the program. The reference function `qx_reference` evaluates the original equality using the complete previous vector.
It tests the residual at zero and one, solves for the next value and checks the residual at that value.

### Selecting word evaluation

The compiler combines equal terms and derives the surviving offsets. It groups translated monomials to test whether the periodic total has a closed update.
If that proof fails, a total request requires a full scan. A known sum alone cannot restore a vector.
A separate proof tracks agreement in low bits. The [single-tap test](../proto/observations/PRECISION.md) checks paths between residues modulo four.

| Result | Consequence |
| --- | --- |
| Sufficient bound within history | A point can replay its dependencies. The vector can also replay from this suffix. |
| Sufficient bound above history | Retain the vector. An explicit deferred request fails. |
| Persistent | A single-tap counterexample survives every common suffix length. |
| Unknown | The proof did not decide this coupled law. Keep the vector. |

`--policy continuous` maintains both vectors and scans requested totals. This is the default.
`incremental` tracks affected sites and can skip unchanged inputs. `deferred` requires enough history and retains a vector under full demand.
`auto` compares point replay with the cost of maintaining the vector. An explicit promotion limit below sites times bound keeps the vector live.
Before a complete suffix exists, replay starts from the declared seed.

On the 4,096-site example, continuous execution evaluated 69,632 sites and scanned 69,632 entries for totals.
Automatic replay evaluated 484 sites and needed no total scans. These are work counts.
`retained` counts peak session and ring storage, excluding the physical world, compiled descriptor and verification arrays.
`transient` counts extra cone storage. `max_restore` counts site evaluations during the largest vector reconstruction.
[The alternating input](../tests/data/observe/alternating.quad) requires 63 steps. Restoring its 17 sites can take 1,071 evaluations.

Run `make precision` for all 65,536 controlled cubics in the compiler and the research harness.
Both found 61,952 persistent laws. Of 3,584 positive results, 768 bounds exceed a 32-entry history.
The four-bit reference found the sufficient bound tight for 3,536 positive cases at that width.

## Mixed boundaries

```sh
p=tests/data/observe/mixed
build/quad explain "$p.quad"
build/quad run "$p.quad" --trace "$p.trace" --policy auto --verify
```

The [mixed example](../tests/data/observe/mixed.quad) connects two predicates of one quantity to a single finite consumer.
An independent affine relation and a word ring advance on the same tick.

```text
sample1: #EvidencePort & {from:"low",to:"first",kind:"%span",timing:"before",rights:"observe"}
```

The source must be a stable `at_least` observation of the stated kind. The destination is a finite command.
A port samples the current interval before each transition. Each sample supplies fresh evidence. An unknown truth permits both values.
The reader checks all thresholds on the same cell together. If both thresholds are unknown, the high bit alone is impossible.
A hexadecimal command mask of `b` therefore permits commands 0, 1 and 3. The raw known bits alone would also permit 2.
The compiler refuses shared dependencies across different source cells until it can prove the joint predicate.
It also refuses cycles through finite answers, overlapping symbolic roles, conflicting producers and attempts to grant choice rights.

Use `set meter.x %span 0 7` for an interval of whole quanta, or `sample` to read again.
Use `step 1:1 1 0` for an affine command and reading followed by two unsigned drive coefficients.
Omit the corresponding arguments if a component is absent. Only an accepted step advances time.
The combined reader supports one append-only finite lane. Its policy selects the word evaluator. The finite part always retains the joint state.
Use the separate authority API for commitments and corrections.

With `qx_request`, submit input replacements in one array. A request can also name a physical model switch.
The session stages the inputs and switch privately, samples predicates, advances each component and publishes one revision.
The frame carries the joint tuple masks and differences, affine belief, requested word view and signed `QoFrame`.
Use `qo_apply` with subscription 1. The observation values include marginal truths. Use the tuple mask when correlations matter.
Call `qx_sample` for retained step evidence within the declared population history. A refused request changes no public state.
A hash of `qx_world` covers physical state. Compare symbolic beliefs, tuple masks and word results separately.

## Parallel finite evaluation

```sh
p=tests/data/observe/parallel
build/quad run "$p.quad" --trace "$p.trace" --workers 3 --verify
```

Set `QpOptions.workers` or `--workers` to a value from 1 to 16, including the caller.
Zero in the C API selects one worker. Link C clients with `-pthread`. Submit requests to each monitor from one caller.
The compiler proves that the finite table for each lane reads no other lane. The pool splits only such replicated tables.
A connected law, shared witness or feedback component stays inside one lane. The pool never runs a world kernel concurrently.
The coordinator alone owns the clock, pending evidence, previous answers and rule state.

The pool assigns disjoint ranges of candidate storage. Eight packed codes always span whole bytes, so adjacent workers never write the same byte.
The coordinator waits for every active worker. A failed range cancels the revision. A successful request merges rows in lane order.
The pool stays live until `qp_close`. The API exposes its size through `qp_workers` and the largest active range count through `QpFrame.partitions`.
`qp_storage` reports pool metadata and the separate thread stack reservation. The latter is outside `qp_memory`.

Use `quad explain` or `qp_serial_reason` to inspect eligibility. Shared physical owners, authoritative sessions and mixed programs use one worker.
If thread creation fails, the monitor keeps the serial path. This contract covers refusals reported by workers, excluding process crashes.
The tests compare one through four workers on uneven ranges and exercise 1,280 late contradictions followed by successful retries.

### Global support and worker costs

Each worker compares old and new whole tuples for its changed lanes. A partial removal can make a previously uncertain field true.
Workers count signed support by declared fact. The coordinator combines these changes by key and evaluates the global rules once.
A field change at the same time can update a join or a closure. Only an accepted physical step advances a delayed rule.

Run `QUAD_MEASURE_WORKERS=1 build/test test_worker_global` to separate the costs on [64 lanes](../tests/data/observe/global.quad).
With `QpOptions.measure`, the frame reports time waiting after the caller finished its own ranges, serial consolidation and rule evaluation, and ordered delta construction.
These are `wait_ns`, `rules_ns` and `delivery_ns`. The last excludes formatting and client transport.
`partial_bytes` counts temporary fact counters. `contributions` counts changes before cancellation.

One local run of 256 steps gave the same 1,980 signed contributions with two, three and four workers.
With four workers, each step averages 9.93 µs of waiting, 0.48 µs of global evaluation and 0.16 µs of ordered delta construction.
Small requests can cost less than the wait. The serial control recomputes base support from the complete view.

### Combined acceptance case

Run `sh tests/combined.sh build/quad`. The [131-lane program](../tests/data/observe/combined.quad) connects three phenomena through typed ports.
It declares a compact representation, an invalid projection, a counted join, a closure and a delayed pipe.
The compiler rejects the hidden input. A trace can use `try switch hidden` to test that refusal without losing the previous representation.

Dropping, restoring and dropping one field at the same tick changes the pair count by -15, +15 and -15.
The delayed result changes on the next accepted step. Broad demand later adds 17,161 pairs.
The 205 requests run under six policies on one, three and four workers.
All 3,690 revisions match the ordered continuous control.
Verification checks every requested view and every available detailed reconstruction.
A refused projection must preserve subsequent results.

## Plan comparison

Run `make -s production-bench >build/comparison.csv` after a build. The 18 workloads use 128 steps each.
The accounting executable measures each monitor separately and checks retained bytes at every revision.
The timing executable uses the ordinary library. It enumerates every assignment of the small source laws before timing.
It checks each requested view against those truth tables. It compares ordered signed rows with continuous execution on the same decoded trace.
Timed delivery consumes every change. It verifies the result against the earlier digest.
Compare the [independent-state control](reports/production-control.csv) with the [state-sharing measurements](reports/production-scale.csv).

### Sharing identical states

For at least 64 independent lanes, the incremental policy can store one common state and a sorted list of exceptions.
The law must be total and deterministic with one seed, complete commands, no readings or edits, and no separate authority or model plan.
A common state includes every register. Its hidden bits can change even if the requested fields stay constant.
Under a common input, equal old states have equal successors. Only previous exceptions and explicit command patches can break this equality.

A missing command or an exception and patch count above one quarter of the population restores the ordinary set vector.
The threshold limits temporary storage for the merged list. The automatic policy can also use this representation when it selects incremental evaluation.
A broad subscription with no rules can update only the exceptional rows when its common answer stays constant.
Checkpoints retain the exact common state and exceptions.

The clustered 65,536-lane comparison takes 259,200 transition visits with sharing and 8,388,608 with independent states.
The benchmark also checks a case with different input encodings but zero decoded changes.
Neither the command log nor this sharing scheme guarantees savings on dense changes.

### Replay reserve and measurement scope

A finite replay can try several candidate starting beliefs before a complete suffix succeeds.
An incomplete prefix uses the declared prior and can visit multiple commands per step.
`qp_reserve` bounds the larger cost for rebuilding predictive state on all lanes.
It returns `UINT64_MAX` without an eligible proof. It excludes the next input, delivery and explicit queries for hidden physical state.
A positive promotion limit below this bound keeps the automatic policy live. Fixed deferred execution refuses the request.
Explicit representation changes must also respect their own recovery reserve.

See [the production results](reports/production-performance.md) for the fixed controls, measured losses, worker costs and reproduction commands.
The [symbolic and temporal measurements](reports/production-profiles.csv) use separate contracts.

## Scheduled authoritative inputs

```sh
p=tests/data/observe/acceptance
build/quad run "$p.quad" --commit "$p.trace" --verify
```

The [acceptance program](../tests/data/observe/acceptance.quad) includes physical quantity observations, two model bindings, explicit commitments and a compacting timeline.
Use `#CommitInput` to replace a nonconserved base quantity outside any model at a positive successor tick. Supply a bounded interval of the declared kind.
Use `#CommitSwitch` to name an owner and its next model. Both declarations require a finite authority and a reachable tick within its journal.
A duplicate target at one tick is an error. These schedules belong to authoritative execution.

At that successor, the session applies all quantity inputs together. It then calls the model maps in owner order and settles the boundary.
A broken map or failed postcondition cancels the entire batch.
A correction replays the same immutable schedule. A checkpoint restores the active binding, stocks, compacted history and rule state.
The authority clips its timeline forecast at the next scheduled input or switch.
Use `qa_commit_if` to require a current timeline permit for one step. A stale permit refuses the command without publishing it.

The integrated C test compares a laws-only world, an observed native operation and strict operation checking.
It injects a late operation fault and retries against the unmodified branch.
It also compares selected and complete streams after corrections, checkpoint restores, signed withdrawals and missed revisions.
The two-record timeline compacts during the test. The immutable command journal remains bounded by the population's history capacity.
