# One evaluator, three ways to run it

`quad-plan` compiles a finite Quad relation and an observation contract. It can switch among continuous, incremental and deferred execution while preserving the same signed tuple stream. Run [the demo](README.md) with `make plan-demo`.

## What the prototype established

In the [shift program](examples/shift.quad), the private phase bit never forgets its initial value. The full state admits no uniform command-only replay bound. The reader requests the newest and oldest bits of a three-stage shift. Exactly eight classes preserve all future answers, compared with 16 fine states. The evaluator can drop all per-lane classes and keep the last three command frames.

Inspect the counterexample to a shorter window.

```sh
build/quad-plan witness proto/plan/examples/shift.quad
```

Compare histories 110 and 111 followed by the same suffix 11. Both give `latest=1`. They disagree on `oldest`. Two frames cannot guarantee the wider answer. A reader asking only for `latest` replays one frame. The engine keeps the remaining evidence so the reader can widen at the same tick.

| Program | Derived result | Decision |
|---|---|---|
| [Ports](examples/ports.quad) | Two inputs affect the successor. Only one can affect any future answer. | Coalesce commands differing only in the unused input. |
| [Correlation](examples/correlation.quad) | Both scalar answer sets are constant. The joint answer needs one frame. | Emit the correlated alternatives. Never infer a unique hidden state. |
| [Identification](examples/identified.quad) | Commands alone cannot recover the state. Two steps with readings suffice. | Accept the external reading as evidence and validate it. |
| [Guard](examples/guard.quad) | The answer never changes. A later reading can contradict an earlier one. | Retain one frame for validation. |
| [Persistent](examples/persistent.quad) | A repeatable cycle preserves two different answers. | Maintain live state. Reject forced deferral. |

The planner derives the guarantees from the program. The scheduling decision also uses workload estimates. An estimate cannot override an absent proof or a history gap.

## Verification

The reference grounds the Boolean equations using the existing Quad network. It advances the complete set of feasible states for every lane, including inactive ones. It checks the signed differences against the previous view and compares every published tuple. It shares parsing and role binding with the planner.

- [Source checks](tests/generated.c) compiled 256 inherited programs. All 2,048 state and command rows matched direct Boolean truth functions.
- [Proof checks](tests/proofs.c) covered 65,617 finite relations. They compared identification, class recovery and request-specific windows with independent algorithms.
- [Execution checks](tests/accept.c) compared 53,760 revisions with the reference. A further 277,104 contradictory packets in the proof sweep failed before a successful retry.
- [CLI checks](test.sh) compared the emitted streams across the four policies where all were eligible. They also checked refusals, a repeatable cycle and execution outside the repository.

These checks run under `make plan-test`, `make research` and `make test`. The verifier admits up to 20 free cells. Enumeration is exponential. Normal execution uses compiled tables.

A clean archive passed `make test` with Apple Clang 21 and GCC 16.2. Clang's address and undefined-behavior sanitizers also passed. The existing runtime suite reported 310 tests and 1,893,031 checks in each build. The whole-world regression script matched all 70 cases in each stepping mode. The planner tests run separately from the runtime test count.

## Measured costs

Run `make plan-bench` for the [workloads](bench.sh). Times are median microseconds per revision on Darwin arm64 with Apple Clang 21 at `-O2`. Each entry is the median of three runs. Each run rotates the four policies over seven trials. Every method consumes the same input and checks the same changes. The continuous control uses the same compiled transitions as the others.

| Workload | Automatic | Continuous | Incremental | Deferred |
|---|---:|---:|---:|---:|
| Dense updates, full demand | 5.749 | 5.634 | 5.734 | 10.951 |
| Local updates, full demand | 0.060 | 2.805 | 0.057 | 7.638 |
| Changing inputs, three lanes | 0.066 | 1.029 | 1.103 | 0.056 |
| Changing phases | 2.369 | 3.355 | 2.611 | 6.852 |
| Alternating demand | 4.099 | 4.022 | 4.050 | 6.793 |
| External reading, two lanes | 0.049 | 0.367 | 0.378 | 0.045 |
| Persistent state, one lane | 0.020 | 0.149 | 0.019 | Refused |
| Five lanes, 16 exceptions | 0.109 | 1.136 | 1.304 | 0.097 |
| Five lanes, 128 exceptions | 0.339 | 1.560 | 1.802 | 0.331 |
| Five lanes, 512 exceptions | 1.700 | 2.039 | 2.210 | 1.669 |

The shift workloads use 1,024 independent lanes. The external-reading and persistent workloads use 128. The first five schedules each issue 1,024 steps. The last three issue 256. A broad change of the default command can update many lanes with one input. An exception overrides that input for one lane and one step.

The changing phases alternate 64 steps of dense updates, 64 of local updates and 64 of sparse demand. Across 1,040 revisions the planner chose 419 continuous, 305 incremental and 300 deferred steps. All methods changed 420,928 lane records. Automatic selection reduced median time by about 29 percent relative to continuous execution and 9 percent relative to the best fixed method. Its most expensive reconstruction still required 3,072 class transitions in one revision. Continuous execution required at most 1,024.

With three requested lanes, automatic execution retained at most 72 bytes of strategy state versus 1,024 for continuous execution. Including the engine record, view and delivery buffers gives 744 versus 1,696 bytes. With full demand and dense updates those totals reached 42,400 and 42,224 bytes respectively. The reader's view and delivery buffers can dominate storage. These measurements exclude allocator overhead and temporary buffers.

Timings include validation, selection, execution, changes of demand and a checksum of the signed changes. They exclude compilation, trace parsing, engine initialization, external evidence production, independent verification, printing and transport. Short timings vary with the machine. The alternating and dense rows show why the planner cannot promise a speedup.

## Limits

This prototype evaluates exact possible answers on independent replicas with one fixed Boolean law per run. It does not select a hidden branch or execute arbitrary native kernels. It does not interpret physical quantities, continuous events or changes of law. The finite observer can grow exponentially. The compiler refuses unsupported shapes and budgets. A history budget too small for deferred execution leaves the live methods available.

The result supports separating legality from pricing. It does not justify using the measured constants as production scheduling thresholds.
