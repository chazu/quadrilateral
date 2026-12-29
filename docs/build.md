# Building, testing and measuring Quadrilateral

Use the [Makefile](../Makefile) from the repository root. The examples below use the default `build/` directory.

## Build the tools

Use GNU Make, `ar`, a C11 compiler with 128-bit integer support, the math library and POSIX threads.
The test scripts use a POSIX shell and standard tools such as `awk` and `sed`.
The standalone check also uses Git and `tar`. The regression runner uses Bash.

```sh
make -j6 all
build/quad check examples/ohm.quad
make observer-example
```

| Target | Result |
| --- | --- |
| `make help` | List targets by task and show examples of variable overrides. This target builds no files. |
| `make` or `make all` | Build the two static libraries, `build/quad` and `build/test`. |
| `make build/quad` | Build the [command-line tool](cli.md) and its library dependencies. |
| `make build/libquad.a` | Build the compiler and runtime for a [C client](production.md#public-interfaces). |
| `make build/libquadkernels.a` | Build the standard kernel library. |
| `make build/test` | Build the C test program. Run `build/test` for all cases or `build/test test_affine` for names containing `test_affine`. |
| `make observer-example` | Build and run [the public client](../examples/observer.c) on a history with a late reading. |
| `make build/village` | Build the [village planner](../examples/village/village.c). Run `build/village --help` for its options. |
| `make village-example` | Build and run [six shifts in Puddlewick](village.md) with seed 1 and a two-shift planning horizon. |
| `make clean` | Remove the entire `build/` tree, including any local files there. |

Set `CC`, `CFLAGS` and `BUILD` on the Make command line to select the compiler, compiler flags and output directory.
The defaults are `cc`, `-O2 -g` and `build`. Make appends the required language, threading, warning and include flags.
Use a separate directory for each compiler or flag set. For example, `make CC=clang BUILD=build/clang all` produces `build/clang/quad`.
See the [macOS SDK example](production.md#recorded-results) for GCC.

## Choose a test scope

| Command | What runs |
| --- | --- |
| `make -j6 production-test` | C and CLI tests, the C client, replay, parallel and integrated cases, compatibility checks and short workload comparisons. Requires no `proto/` tree. |
| `make standalone-test` | Build and test a temporary Git archive of committed `HEAD` with no research sources or build products. Working tree edits stay outside the archive. |
| `sh tests/standalone.sh REVISION` | Apply the same check to a commit that contains the production test targets. |
| `make -j6 test` | Run `production-test` and `research`. |
| `make -j6 research` | Run the finite semantics harness, observation and interface experiments, and research planner tests. |
| `make -j6 precision` | Check all 65,536 controlled cubic laws with the production compiler and the research evaluator. |
| `make -j6 asan` | Run `test` under AddressSanitizer and UndefinedBehaviorSanitizer in `build/asan`. |
| `make -j6 tsan` | Run `production-test` with Clang ThreadSanitizer in `build/tsan`. |

[Whole-world regression checks](../tests/regress/README.md) run separately.
They compare end values, boundary counts and world hashes for both rate-kernel and group execution.

```sh
bash tests/regress/run.sh build
QUAD_CHECK=1 bash tests/regress/run.sh build
QUAD_LAWS=1 bash tests/regress/run.sh build
```

## Measure production execution

Use the same build and machine layout to compare work and memory.
Wall time depends on the host. The [performance report](reports/production-performance.md) defines the measurements and their limits.

| Target | Comparison |
| --- | --- |
| `make serial-bench` | Dependency-based observation delivery and full scans of prebound fields. Includes a deliberate wrong-answer check. |
| `make production-bench` | Finite policies and worker counts on 18 workloads. A separate accounting build measures allocations and writes `build/plan-usage.txt`. |
| `make profile-bench` | Affine beliefs and elimination, word replay and full vectors, and temporal advancement with and without predictions. |

```sh
make -s all
make -s production-bench >build/repeat.csv
awk -f tests/compare-bench.awk docs/reports/production-scale.csv build/repeat.csv
make -s profile-bench >build/profiles.csv
```

The comparison checks request shapes, work, delivery, memory and output digests. It ignores elapsed times and missed time targets.
For the scalar CSV alone, use `build/observer-bench` after building the target. Its `--source` option prints a sample program.
Its `--damage` option deliberately fails a reference check.

For a short finite comparison, run both executables with `--quick`. The second reads the first one's output from standard input.

```sh
make -s build/plan-memory build/plan-bench
build/plan-memory --quick >build/quick-usage.txt
build/plan-bench --quick <build/quick-usage.txt >build/quick.csv
```

The [scale test](../tests/scale.sh) uses `build/plan-bench --quick --damage` to check that a wrong answer stops verification.
Quick runs use fewer steps and smaller populations. Read the `lanes` column for the actual size.

### Focused C measurements

These environment variables enable extra output or a full sweep for the specified test.

```sh
make -s build/test
QUAD_MEASURE_SHARED=1 build/test test_observe_family
QUAD_MEASURE_JOIN=1 build/test test_relation_index
QUAD_MEASURE_FIDELITY=1 build/test test_fidelity_cost
QUAD_MEASURE_WORKERS=1 build/test test_worker_global
QUAD_WORD_SWEEP=1 build/test test_word_precision
```

## Research executables

The [research index](../RESEARCH.md) links proofs and experiments to the implementation.
The production CLI is `build/quad`. The research planner is `build/quad-plan` and has [its own command syntax](../proto/plan/README.md).

| Target | Purpose |
| --- | --- |
| `make plan` | Build `build/quad-plan` with its embedded role declarations. |
| `make plan-demo` | Explain a finite relation, print a witness and run verified traces. |
| `make plan-test` | Run the planner's C and CLI suites. |
| `make plan-bench` | Compare research policies for changing requirements and evidence. |
| `make components-bench` | Measure connected groups and shared dependencies. |
| `make scale-bench` | Compare the research planner's serial and parallel methods. `TICKS` sets the number of steps, default 128. |

### Observation experiments

`make observations` runs the [observation suite](../proto/observations/README.md). `make observation-bench` includes larger cases and timings.
Use `make TARGET` to run a focused experiment.

| Question | Checks | Timings |
| --- | --- | --- |
| Changing demand | `dynamic` | `dynamic-bench` |
| Nonlinear recurrence | `nonlinear` | `nonlinear-bench` |
| Moving readers | `moving` | `moving-bench` |
| Recovery from branching histories | `recovery` | `recovery-bench` |
| Dated evidence and corrections | `history` | `history-bench` |
| Restart, affine recovery and switching | `restart`, `affine`, `switching` | See the linked [research results](../RESEARCH.md). |

`make infer` checks polynomial inference. Supply `LAW` to select an instance and `LAW_FILE` to select its source file.

```sh
make infer LAW=gated
make infer LAW=ring LAW_FILE=proto/observations/laws.quad
```

### Interface experiments

`make interfaces` runs every [interface experiment](../proto/interfaces/main.c).
Each name in the table is also a Make target. For example, `make causal` checks whether a choice survives future inputs.

| Subject | Targets |
| --- | --- |
| Choices and composition | `causal`, `composition`, `modes`, `joint` |
| Observation contracts | `delivery`, `measure`, `operations`, `publication`, `early` |
| Typed computation | `primitives`, `recursion`, `shape`, `indexed` |
| Time and cost | `trajectory`, `interior`, `cost` |
| Timings | `shape-bench`, `indexed-bench`, `interior-bench`, `cost-bench` |
