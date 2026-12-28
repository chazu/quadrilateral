# Committing one history

[Milestone 6](../../docs/milestones.md#6-authoritative-execution) separates choosing an admissible successor from publishing that choice.

Use `quad-plan commit` for the experiment below.
The production [`quad run --commit` journal](../../docs/cli.md#authoritative-journals) can also replay scheduled physical inputs, model switches, rules and forecasts.
See [the isolation contract](../../docs/observations.md#native-effects) for kernel requirements.

## Authority over successors

The [source declaration](examples/authority.quad) gives the evaluator the whole current state and the entire choice of successor. The environment can supply any command. The evaluator sees the command before it chooses. An authority program has one known initial state, one lane and a bounded journal. The compiler refuses partial rights, hidden readings, extra rules and fidelity changes in this profile.

```sh
make plan-test
build/quad-plan explain proto/plan/examples/authority.quad
build/quad-plan explain proto/plan/examples/guess.quad
```

The [compiler](compile.c) allows an empty successor set only for an authority declaration. The ordinary observation planner still requires a total relation. The [strategy](authority.c) starts with all states. Remove each state with a command that has no successor among the remaining states. Repeat simultaneous removals until the set stabilizes.

Each surviving state has a response to every command. The strategy chooses the lowest surviving successor in register order. Induction proves that this choice works indefinitely. The first removal round identifies an immediately defeating command. Each later removal gives a command that forces every response into an earlier round. This proves necessity and gives a counterexample strategy for the environment.

In the positive example, choosing the lowest legal successor would allow the next command to defeat the evaluator. The safe policy chooses state 2 or 3. In [the guessing relation](examples/guess.quad), set each successor bit equal to the next command. An evaluator that knows the whole word can witness any finite sequence. Every first commitment lets the environment defeat it with the second command.

The [independent check](tests/authority.c) enumerated all closed regions for 262,144 three-state relations with two possible commands. Exactly 499,107 of 786,432 starts admitted a strategy. Every winning decision and every losing command checked against the raw rows. The result agrees with the earlier [causal study](../interfaces/CAUSAL.md). The real propagation network also agreed with both projected source programs.

## Batch publication

```sh
build/quad-plan commit proto/plan/examples/authority.quad proto/plan/examples/authority.trace --verify
```

[The command processor](commit.c) implements a bounded experiment in a single process. The declaration's name identifies a world instance. The current state lives in its `actual` cell. The population's history capacity counts all accepted journal rows, including starts and ends.

| Request | Effect |
|---|---|
| `batch start 1 0 end` | Start a lifetime, perform two steps and end it in one publication. Only a step advances time. |
| `batch 1:3` | Supply command 1. After advancing, require detailed successor 3. An assertion can reject a choice. It cannot direct the strategy. |
| `correct 2 0` | Replace the step at journal position 2 with command 0. Reevaluate all later constraints. Positions start at 1. |
| `mark` | Save the settled world and its journal in one checkpoint slot. |
| `restore` | Install the checkpoint as a new revision. Retract superseded entries. |
| `try batch ...` | Continue after a semantic refusal. The same prefix works for a correction or restore. Syntax and internal failures stop execution. |

Each batch starts in a private world built from the same intermediate representation. The evaluator loads the current snapshot. It stages the old state, command, chosen successor and old observation together in the original law network. It propagates the row, writes the chosen state, then advances the actual world clock. Starts and ends use `qw_start` and `qw_end`. The choice table authorizes the row. Propagation checks it a second time.

The optional assertion uses a separate set cell constrained equal to the instance's actual state. A conflicting `qw_input_set` changes the base and log before returning a contradiction. The evaluator discards the entire private world on failure. No intermediate result reaches the reader. A successful correction replays the changed journal from zero. A restore loads the saved snapshot into a fresh private world.

Publication identifies the previous revision and the new revision. Signed rows replace journal positions. A separate signed fact describes the live answer, if any. A batch can contain a complete lifetime with no final live fact. A restart allocates a new identity even if the answer stays equal. A restore reinstates earlier identities and preserves the highest allocated identity. It never reuses an abandoned identity for a different lifetime.

## Evidence and limits

In [the trace](examples/authority.trace), an assertion fails at tick 5. The published state remains at revision 1 and tick 2. The corrected batch succeeds. A later edit would break the same assertion and fails atomically. Restore removes six journal rows and returns to tick 2 at revision 4. A subsequent start receives identity 3.

The [tests](tests/authority.sh) injected a contradiction at each of 32 successive positions. Each failed input changed the private change log. The tests checked the old world hash, time, log length, journal, revision and live answer. They also tested failures during lifetime changes, capacity exhaustion and 384 successful corrections. A separate reader consumed only the text stream and checked each revision against the example's truth function. With `--verify`, the planner grounds the original relation independently. It also replays the journal on a new world after each attempt and checks the resulting hash, time, lifecycle and rows.

The journal and one checkpoint stay in memory. Corrections take linear replay work. The research profile excludes external kernels, model maps and irreversible effects. The proof assumes a single writer and a local reader that can accept a whole revision. Process crashes, transport errors and arbitrary kernel rollback remain outside the guarantee. The experiment leaves the [world publication behavior](../interfaces/PUBLICATION.md) unchanged.
