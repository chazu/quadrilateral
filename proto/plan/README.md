# Observation-driven execution

Build one evaluator from a Quad relation and a set of requested Boolean fields. The unit of work is one replica of the same law. Each replica receives a command and, optionally, a reading supplied by an external producer. The reader asks for any subset of replicas at each settled boundary.

## Acceptance plan

1. Use the existing front end and exact joint projection to compile ordinary Boolean laws. Derive dependencies, predictive equivalence and recovery bounds from the declared relation. Reject missing transitions and ambiguous query definitions.
2. Implement continuous execution, incremental maintenance and deferred replay behind one signed observation stream. Explain admission and cost decisions. Never discard information needed for a later demand or for validation.
3. Compare every published tuple and transition against an independent continuous evaluator. Include branching, correlation, external readings, inadequate history, invalid evidence and switches under changing demand.
4. Measure the complete plan against fixed strategies on identical traces. Report retained state, recovery work and costs even when selection loses.

Keep this prototype separate from the production kernel interface. Replicas are independent. Coupled coordinates within each replica share one joint relation.

## Compile a plan

From the repository root, run

```sh
make plan
build/quad-plan explain proto/plan/examples/shift.quad
make plan-test
```

The tool loads [the role declarations](schema.quad) and the supplied program through the existing Quad front end. Laws can use Boolean equality, negation, AND, OR and Boolean set tests. The [port example](examples/ports.quad) connects two phenomena. Use ordinary author-defined instance names. Within each role, names sort lexically, low bit first.

| Declaration | Contract |
|---|---|
| One `#Population` | Independent replicas, 1 through 1,048,576. The history budget counts complete input frames from 0 through 256. |
| One to six `#Register` instances | Pair a current cell with its successor. An omitted initial Boolean allows both values. Initial choices are independent. |
| Zero to three `#Command` instances | Current external input bits. Every state and command must admit a successor. |
| Zero or one `#Reading` | If present, the producer supplies this field of the successor after every step. There is no initial reading. |
| One to six `#Observe` instances | Read these fields together at a boundary. The result is the exact set of feasible tuples. A singleton identifies the actual tuple. |

The [compiler](compile.c) uses [exact joint projection](../interfaces/COMPOSITION.md) to eliminate intermediate cells. Each query and sensor must be a function of current state alone. A step can branch. Private assignments contribute existence, not probability or multiplicity. This profile does not authorize the evaluator to commit one branch. The compiler refuses partial transitions, unsupported obligations on role records, kernels, model maps and non-Boolean cells. Limits include 60 cells, 128 propagators, eight cells per elimination scope and 255 reachable nonempty state sets.

## What the guarantees mean

The [analysis](analyze.c) computes three different results.

1. It flips each state or command coordinate in turn. A change to the joint successor set or a requested bit gives an exact dependency for that relation. In [correlation](examples/correlation.quad), the command changes only the correlation between two unknowns.
2. Starting with all pairs of states, it follows transitions with equal commands and, when available, equal successor readings. The first layer without conflicting endpoints gives the minimum uniform identification horizon. It tests both full state and the requested tuple. The sets descend. A repeated set with disagreement proves that no such bound exists.
3. Starting from the declared prior, it collects every reachable set of possible states. These sets are called beliefs. Each input deterministically advances a belief by relational image and reading restriction. Empty means impossible evidence. Refine a partition by current answer and successor classes for every input until stable. Two beliefs share a class exactly when every future answer and refusal agrees. The compiler coalesces input symbols only when their transitions agree on every reachable class.

For replay, build a graph of distinct predictive class pairs. Follow the same valid input from both classes. Keep the edge only when the successors still differ. A surviving path of length h witnesses a suffix insufficient for restart. A cycle defeats every finite length. Otherwise the number of rounds removing sources is the minimum sufficient length. A single class needs no history.

A finite replay bound concerns exact sets, even when no actual hidden state is identifiable. Conversely, a reading can distinguish states but still require validation against an earlier prefix. The current plan refuses deferred execution if an input can be valid in one reachable class and invalid in another. On the remaining plans each accepted symbol works from every reachable class. Replay from the initial class therefore works on any complete retained suffix of sufficient length. Before that length the log must begin at the actual start.
