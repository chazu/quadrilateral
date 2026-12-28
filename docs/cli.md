# Quad command reference

Build the executable with `make all`. Run the examples from the repository root.
In the syntax below, `FILE...` means one to 64 source files compiled together. Square brackets mark optional arguments.

```text
build/quad check FILE...
build/quad ir FILE...
build/quad explain FILE... [--observe NAMES]
build/quad transfers FILE...
build/quad run FILE... [WORLD_OPTIONS]
build/quad run FILE... --joint [--from X] [--input PACKET] [--to Y]
build/quad run FILE... --trace TRACE [--policy NAME] [--promotion-budget N] [--workers N] [--verify] [--quiet]
build/quad run FILE... --commit JOURNAL [--workers N] [--verify] [--quiet]
```

Choose one form of `run`. Use a world run for cell values or scalar changes, `--joint` for a single finite query, and `--trace` for successive requests.
Only `--commit` exercises the authority to choose and publish a successor.

## Inspect a program

| Command | What to look for |
| --- | --- |
| `check` | Source diagnostics or a count of phenomena, cells, laws and kernels. A well-typed relation can have zero feasible rows. |
| `ir` | The intermediate representation (IR), including kinds, cells, port bindings, dependencies, observation names and signal bit positions. |
| `explain` | For a finite law, the requested fields, causes, proof assumptions, recovery bounds, witnesses and reasons for refusal. Other programs print the IR. |
| `explain --observe NAMES` | Select one or more distinct finite answer fields in a comma list. Omit the option or use `'*'` for all fields. |
| `transfers` | The stocks a kernel moves, the endpoints and the source interaction that declares each transfer. |

```sh
build/quad check examples/thermal.quad examples/two-rooms.quad
build/quad transfers examples/tank.quad
build/quad ir tests/data/observe/shift.quad
build/quad explain tests/data/observe/shift.quad --observe latest
```

The shift program needs one complete command for `latest` and three for both visible fields.
The hidden phase can remain unknown. A proof for the answers need not identify the entire state.

## Run a world

Without `--until`, an ordinary run settles the world at time zero. A program with declared observations prints those results by default.
Otherwise the tool prints the public cells. Use `--show` for cells and `--observe` for observations. You can request both in an ordinary table.

| Option | Meaning |
| --- | --- |
| `--until TIME` | Run through this time. The table includes the initial and final samples. |
| `--every TIME` | Set a positive sampling interval. The default interval equals `--until`. The scheduler can take smaller internal steps. |
| `--show PATHS` | Print a comma list of cell paths in the requested order. Use the cell paths in `quad ir`. |
| `--observe NAMES` | Select named observations with a comma list, or use `'*'`. Results follow IR order. |
| `--set CELL=VALUE@TIME` | Replace a writable input with an atom, quantity or interval. |
| `--switch OWNER=MODEL@TIME` | Call the declared map to change the physical model of a phenomenon. |
| `--changes` | Print a snapshot and signed revisions for selected observations. Requires declared observations. Incompatible with `--show`. |
| `--scan` | Imply `--changes` and reread every selected observation at each sample. Use this as the control for dependency-based delivery. |
| `--group` | Use the experimental group stepper for interactions with rates. See [ADR 0027](adr/0027-the-host-steps-a-group-of-stocks.md). |
| `--seed N` | Set the world seed. The default is `1`. |
| `--laws` | Evaluate the source laws for library operations. This option takes precedence over `--check-kernels`. |
| `--check-kernels` | Compare library operations with their source laws at settlement. A failed check stops the run. |

A world time uses seconds by default. Accepted suffixes are `ms`, `s`, `min`, `h` and `d`. The tool rounds to the nearest world tick.
Use a positive `--until` with scheduled inputs or switches. A run accepts up to 256 of these options in total.
The runtime processes them by time, then in command-line order for ties. Each time must lie within the run.

For a quantity in `--set`, give a decimal in the coherent unit without a unit suffix. Use `LOW..HIGH` for an inclusive range.
Both endpoints must fit the cell's scale. A stock changes by transfer. A derived value follows its laws.

```sh
build/quad run tests/data/observe/quantity.quad --until 2s --every 1s \
    --set meter.x=0.003..0.005@1s --observe fine,whole,reached
build/quad run tests/data/observe/basic.quad --changes --observe signal \
    --until 3s --every 1s --set flag.active=true@1s --set flag.active=false@2s
```

The quantity example divides the input by four. The decimal enclosure spans 0.00075 to 0.00125 meters.
The whole-quantum answer spans zero to two millimeters. The threshold at one millimeter remains unknown.

In the Boolean example, `-` withdraws the old answer and `+` supplies its replacement.
The last frame reports `changes=0`. The revision still advances.
The table uses seconds. Frame headers report ticks, with the tick scale in `quad ir`.

### Switch a physical model

The [store example](../tests/data/observe/models.quad) binds the same port to two models.
The map transfers the conserved stock when the active model changes.

```sh
build/quad run tests/data/observe/models.quad --until 2s --every 1s \
    --observe active,binding --switch store=small@1s --switch store=wide@2s
```

At one second the active model is `small` and the port resolves to `store.small.output`.
At two seconds it resolves to `store.wide.output`.
Here `--switch` names a physical model. A finite trace uses `switch NAME` to select a [certified representation](observations.md#real-model-changes).

### Compare evaluation methods

The [heat library](../library/heat.quad) declares a conduction law and a kernel operation that evaluates it.
Run the same [two rooms](../examples/heat-rooms.quad) with the source laws and the checked operation.

```sh
build/quad run library/heat.quad examples/heat-rooms.quad --laws \
    --until 30min --every 10min --show living.temperature,cellar.temperature,wall.power
build/quad run library/heat.quad examples/heat-rooms.quad --check-kernels \
    --until 30min --every 10min --show living.temperature,cellar.temperature,wall.power
```

To evaluate a group of stocks with the experimental stepper, select `--group`.
The sampling interval controls the table. The group stepper chooses its own internal boundaries.

```sh
build/quad run examples/tank.quad --seed 7 --group --until 2min --show tank.volume
```

## Query a finite relation

A state number packs register bits in the order that `quad ir` prints, starting at bit zero.
A packet is a command with an optional successor reading. The two parts use separate bit positions.

| Option | Meaning |
| --- | --- |
| `--joint` | Restrict the full set of feasible transitions, then return the possible answer tuples. |
| `--from X` | Select a decimal predecessor state. The default is the declared prior. Use `'*'` to consider every state. |
| `--input PACKET` | Supply `COMMAND` or `COMMAND:READING`. Omitted input leaves evidence unknown. Include the colon only when the program declares a reading. |
| `--to Y` | Select a decimal successor state. The default is every state, equivalent to `'*'`. |

Each packet component accepts a decimal value, `?` for unknown, or `VALUE/KNOWN_MASK` in decimal.
For example, `1/3` fixes the two lowest bits to one and zero respectively. All bits outside the known mask must be zero.
Quote `*` and `?` in shell arguments to prevent filename expansion.

```sh
build/quad run tests/data/observe/joint.quad --joint --input 1
build/quad run tests/data/observe/joint.quad --joint --from '*' --to 3
```

For input 1, the first command reports two possible pairs.

```text
rows=8 before=f commands=2 after=6 answers=6
tuple left=1 right=0
tuple left=0 right=1
```

`rows` counts distinct predecessor, command and successor triples. The other header values are hexadecimal **sets**.
Bit `i` means that value `i` occurs in at least one matching triple. Mask `6` admits tuples 1 and 2.
Each field alone is unknown, but the two fields must differ. An empty query prints `rows=0` and zero masks.

## Process a trace or journal

Supply one request per line. Use whitespace between arguments, blank lines for separation and `#` after whitespace for a comment.
Use `--trace -` or `--commit -` to read standard input. Source files and request files have different grammars.

| Option | Scope |
| --- | --- |
| `--trace TRACE` | The compiled declarations determine the request grammar. See [finite](#finite-traces), [timeline](#timeline-traces), [affine](#affine-traces), [word](#word-traces) and [mixed](#mixed-traces) traces. |
| `--commit JOURNAL` | Process [authoritative batches](#authoritative-journals) for a program with `#Authority`. |
| `--verify` | Check the requested results during execution. The reference depends on the program, as described below. |
| `--quiet` | Suppress per-request output. Keep the summary, worker report when requested, and errors. |
| `--workers N` | Request 1 through 16 workers, including the caller. The default is one. Only independent finite replicas can split. |
| `--policy NAME` | Select a trace evaluation policy. Available choices depend on the trace type. |
| `--promotion-budget N` | Set a positive work reserve for an explicit replay or model policy. Omission means no explicit limit. |

Use `--seed`, `--laws` and `--check-kernels` when a run constructs a physical world.
Keep world sampling, display, `--group` and scheduled command-line options separate from `--joint`, `--trace` and `--commit`.
Trace requests control their own clock and selections.

### Finite traces

A lane is an independent replica of a declared law. A finite trace starts with all answer fields and no lanes selected.
Lane numbers start at zero. Step numbers start at one. A packet uses the [finite query syntax](#query-a-finite-relation).

| Request | Effect |
| --- | --- |
| `watch all`, `watch none`, `watch 0 7 11` | Replace the selected lanes. List distinct lane numbers in increasing order. |
| `fields NAME ...`, `fields *` | Replace the selected fields or request them all. Separate names with spaces. |
| `step PACKET [LANE=PACKET ...]` | Advance every lane by one tick. Each sorted, distinct override replaces the full packet for that lane for this step. |
| `step @T PACKET [LANE=PACKET ...]` | Take one transition with successor tick `T`. It must exceed the current tick. |
| `correct STEP LANE READING` | Replace a retained reading inside the edit window. Use `?` to withdraw it. The original command stays fixed. |
| `mark` | Save the selection, state and evidence in one reusable checkpoint. This request publishes no revision. |
| `restore` | Restore the checkpoint. Publish the replacement view with a higher revision and a different lineage. |
| `switch NAME` | Request a certified `#Representation` at the same tick under `fidelity` or `auto`. |
| `try REQUEST` | Continue after contradictory evidence or an inapplicable representation switch. Other errors stop the trace. |

```sh
printf 'watch 0 130\nstep 1:1\ntry step 1:1 130=0:0\nstep @5 0:?\n' |
    build/quad run tests/data/observe/history.quad --trace - --workers 3 --verify
```

The contradiction rejects the entire attempted step, including lanes outside the selection.
The next accepted step reaches tick 5. A change of fields can retract and insert tuples at the same tick.
Apply all changes in a revision together. The `revise` lines name the valid step and time of a corrected answer.

Verification compares the joint view and ordered changes with continuous evaluation.
It also applies each frame to a separate reader and checks available detailed reconstructions.

### Evaluation policies

| `--policy` | Finite trace | Word trace |
| --- | --- | --- |
| `continuous` | Keep full state sets and evaluate every lane. This is the `qp_open` default in C. | Maintain the full vector and scan requested totals. **CLI default for words.** |
| `incremental` | Reuse stable results and share identical states when eligible. **CLI default for finite traces.** | Track which sites need evaluation after a change. |
| `deferred` | Require certified replay, sufficient history and a compatible reserve. Missing evidence can require live state. | Require a recovery bound that fits. Full demand can restore the vector. |
| `composed` | Evaluate certified groups of connected laws. Use the joint evaluator if a split loses information. | Unavailable |
| `fidelity` | Start with the full certified representation. Use `switch` for manual changes. | Unavailable |
| `auto` | Choose live execution or replay. For eligible representations, use demand, guards, declared cost and reserve. | Choose between a vector, affected sites, point replay and a proved total update. |

A promotion restores detail. The reserve counts predictive table visits, group replay visits, representation work or word site evaluations, depending on the method.
A time or memory limit requires separate measurement. Use `--promotion-budget` only with `auto`, `deferred`, `composed` or `fidelity` where supported.
Use `quad explain` to inspect the proof. Use `--verify` to check the execution.

```sh
p=tests/data/observe
build/quad run "$p/coupled.quad" --trace "$p/coupled.trace" --policy composed --workers 3 --verify --quiet
build/quad run "$p/models.quad" --trace "$p/models.trace" --policy fidelity --verify
build/quad run "$p/fidelity.quad" --trace "$p/fidelity.trace" --policy auto --promotion-budget 1 --verify
```

### Timeline traces

A `#Timeline` with `#Crossing` questions uses the world scheduler. A timeline trace takes no `--policy`.
Times are integer world ticks. Bounds and levels are whole quanta of the timeline's scalar.

| Request | Effect |
| --- | --- |
| `clock NAME` | Select a declared timeline. The first timeline in IR order is the default. |
| `predict END [LOW HIGH]` | Predict crossings through `END`, optionally conditional on an endpoint interval. The clock stays fixed. |
| `input T RATE` | Announce a speed bound at tick `T`. This revokes the previous forecast. A rate is 0 to 1,000,000 quanta per tick. |
| `advance REVISION T` | Use the current prediction's revision to advance through a safe tick. |
| `sample T LOW HIGH` | Supply an endpoint measurement. A sample cannot cross a pending rate change. |
| `correct INDEX LOW HIGH`, `correct INDEX ?` | Replace or withdraw a retained measurement. Record indices start at one and count unsampled scheduler boundaries too. |
| `seal` | Close the interval to edits when every crossing has a forced or excluded verdict. |

```sh
p=tests/data/observe/clock
build/quad run "$p.quad" --trace "$p.trace" --verify
```

Read `revision=` and `safe=` on the **tentative event** line. The `@` header identifies the delivery frame.
In this trace, `input 4 3` revokes the first prediction. The next prediction permits `advance 3 4`.
An endpoint condition can narrow a first-hit window. The scheduler still uses the earliest safe limit without that assumption.
Verification compares the signed reader with fresh world reads.

### Affine traces

Use `#AffinePlan` for Boolean equations built from exclusive OR and constants, including equivalent expressions the compiler can certify.
A request bit is `0`, `1` or `?`. The reader starts with every possible state.

| Request | Effect |
| --- | --- |
| `read BIT` | Filter the states at this tick with a sensor reading. |
| `step COMMAND:READING` | Apply a command, then filter the successor states with a reading. Either bit can be unknown. |

```sh
p=tests/data/observe/chain
build/quad run "$p.quad" --trace "$p.trace" --verify
```

`free` counts independent unknown bits. `target` can be known before the full state.
The 32-bit example identifies the target at step 16 and the state at step 31.
The standalone affine evaluator accepts `continuous` and `auto`. Both use the same representation. Verification solves a separate system of equations.

### Word traces

A `#WordPlan` names a `#Word32` recurrence on a periodic ring. Values wrap modulo 2³².
Site `i` starts at `seed + i` using the plan's seed. It is independent of the CLI world seed.

| Request | Effect |
| --- | --- |
| `watch SITE` | Read a zero-based site at this boundary. |
| `watch total` | Read the wrapping sum of all sites. A proof can let the evaluator update the sum directly. |
| `watch all`, `watch none` | Request the full vector or withdraw the selection. The initial selection is empty. |
| `step A B` | Advance one tick. Unsigned 32-bit integers `A` and `B` supply drive `A*(i+1)+B` at site `i`. |

```sh
p=tests/data/observe/ring
build/quad run "$p.quad" --trace "$p.trace" --policy auto --verify --quiet
```

The summary separates site evaluations (`work`), entries read for totals (`scans`) and the largest vector reconstruction (`max_restore`).
Verification evaluates the original equality on a complete reference vector.

### Mixed traces

An `#EvidencePort` connects a typed interval predicate to a finite command before a transition.
A mixed session publishes the finite tuples, physical observations and selected symbolic results in one revision.
Its policy controls the word evaluator when present. The finite consumer retains its joint state.

| Request | Effect |
| --- | --- |
| `set PATH KIND LOW HIGH` | Supply a closed interval of integer quanta of the declared kind, for example `set meter.x %span 0 7`. |
| `switch OWNER MODEL` | Switch a physical model at this boundary. |
| `sample` | Read the current boundary again. |
| `read BIT` | Supply the affine reading when an affine law is present. |
| `watch SITE`, `watch total`, `watch all`, `watch none` | Select word output when a word law is present. |
| `step [COMMAND:READING] [A B]` | Advance once. Include the affine packet for an affine law and both drive coefficients for a word law, in that order. |

```sh
p=tests/data/observe/mixed
build/quad run "$p.quad" --trace "$p.trace" --policy auto --verify
```

The packet in `step 1:1 1 0` belongs to the affine law. The finite consumer receives its evidence through the declared ports.
When both thresholds on the same interval are unknown, the high threshold alone cannot hold.
The finite command mask `b` therefore admits 0, 1 and 3. The [mixed example](observations.md#mixed-boundaries) explains the correlation.
Verification checks finite projections, affine elimination and word evaluation for the components present.

## Authoritative journals

A finite query can return several legal successors. A `#Authority` declaration specifies who may choose one and which commands the environment may supply.
Use `--commit` to run a journal. The session starts dormant. It requires a known initial state and a strategy that can handle every permitted command.

| Request | Effect |
| --- | --- |
| `batch ITEM ...` | Commit one or more items in order as one revision. Items are `start`, a decimal command, `COMMAND:EXPECTED_STATE` or `end`. |
| `mark` | Save the world, journal and derived state without publishing a revision. |
| `restore` | Return to the checkpoint and publish the withdrawals and replacements in a fresh lineage. |
| `correct POSITION COMMAND[:EXPECTED_STATE]` | Replace an editable command and replay the rest of the journal. Positions start at one and include starts and ends. |
| `try batch ...`, `try correct ...`, `try restore` | Continue after a semantic refusal. Syntax errors, kernel faults, allocation failures and snapshot errors stop execution. |

A command advances one tick. Starts and ends do not.
The number after the colon checks the chosen state. It cannot force the evaluator to choose a different witness.
A failed batch leaves the published state, history and revision intact. `#CommitInput` and `#CommitSwitch` schedule physical changes on the journal's clock.

```sh
p=tests/data/observe/acceptance
build/quad explain "$p.quad"
build/quad run "$p.quad" --commit "$p.trace" --verify
```

The trace exercises scheduled inputs, model switches, a false postcondition, correction and restore.
Verification checks a reader that consumes signed changes and a fresh replay of the accepted journal.
See [authority over a successor](observations.md#authority-over-a-successor) for the causal guarantee and [batch isolation](observations.md#atomic-application-calls) for kernel requirements.

## Interpret a refusal

The tool returns zero on success. A handled `try` refusal can occur in a successful run.
For an unhandled failure, inspect the diagnostic and the trace line, if present.
Use `quad ir` to check paths and bit numbers. Use `quad explain` to check assumptions and [reasons for refusal](production.md#diagnose-a-refusal).

The [research planner](../proto/plan/README.md) has its own commands and trace grammar.
Use [the build guide](build.md) for the tests and benchmark executables.
