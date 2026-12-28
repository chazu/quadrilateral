# Committing one history

[Milestone 6](../../docs/milestones.md#6-authoritative-execution) separates choosing an admissible successor from publishing that choice.

## Authority over successors

The [source declaration](examples/authority.quad) gives the evaluator the whole current state and the entire choice of successor. The environment can supply any command. The evaluator sees the command before it chooses. An authority program has one known initial state, one lane and a bounded journal. The compiler refuses partial rights, hidden readings, extra rules and fidelity changes in this profile.

```sh
make plan-test
build/quad-plan explain proto/plan/examples/authority.quad
build/quad-plan explain proto/plan/examples/guess.quad
```

The [compiler](compile.c) allows an empty successor set only for an authority declaration. The ordinary observation planner still requires a total relation. The [strategy](authority.c) starts with all states. Remove each state with a command that has no successor among the remaining states. Repeat simultaneous removals until the set stabilizes.

Each surviving state has a response to every command. The strategy chooses the lowest surviving successor in register order. Induction proves that this choice works indefinitely. The first removal round identifies an immediately defeating command. Each later removal gives a command that forces every response into an earlier round. This proves necessity and gives a counterexample strategy for the environment.

In the positive example, choosing the lowest legal successor would allow the next command to defeat the evaluator. The safe policy chooses state 2 or 3. In [the guessing relation](examples/guess.quad), set each successor bit equal to the next command. This witnesses any finite word if the whole word is known. Every first commitment lets the environment defeat it with the second command.

The [independent check](tests/authority.c) enumerated all closed regions for 262,144 three-state relations with two possible commands. Exactly 499,107 of 786,432 starts admitted a strategy. Every winning decision and every losing command checked against the raw rows. The result agrees with the earlier [causal study](../interfaces/CAUSAL.md). The real propagation network also agreed with both projected source programs.
