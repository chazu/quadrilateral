# Quadrilateral

Quadrilateral is a declarative language and a C11 runtime for simulation.
A `.quad` program describes a world with typed records, physical quantities and laws.
The compiler connects the records. The runtime narrows the possible values, advances the world and answers questions about its history.

A law can answer several questions. Given voltage and resistance, Ohm's law determines current.
Given current and resistance, the same law determines voltage. Ranges of inputs give ranges of possible answers.

**Start with [Run the goblin fair with Quadrilateral](docs/getting-started.md).**
Time a clockwork snail race, control a slime dunk tank and find a ghost with a missing reading.
The [printable guide](output/pdf/quadrilateral-goblin-fair.pdf) includes all eight [simulation and trace files](examples/fair/) as attachments.

**Continue with [Plan supper in Puddlewick](docs/village.md).**
Simulate a goblin village where the cook and the carpenter need the same firewood.
Replay a rainy day, compare plans and find the smallest wood reserve that guarantees supper.
The [printable village guide](output/pdf/quadrilateral-puddlewick.pdf) includes the [model, C program and survey script](examples/village/).

## Build and run

Use GNU Make, a C11 compiler with `__int128` support such as Clang or GCC, and a POSIX environment with threads.
Run these commands from the repository root. Use `make help` to list targets and build options.

```sh
make -j6 all
build/quad check examples/ohm.quad
build/quad run examples/ohm.quad --show lamp.current,heater.voltage,sensor.voltage
```

```text
lamp.current    0.12 A
heater.voltage  50 V
sensor.voltage  0.95 .. 2.1 V
```

[The source](examples/ohm.quad) gives the sensor a current range of 10 to 20 mA and a resistance range of 95 to 105 ohms.
The minimum voltage is 0.01 A times 95 ohms. The maximum is 0.02 A times 105 ohms.

For a world that evolves over time, follow a tank as it fills and drains.

```sh
build/quad run examples/tank.quad --until 20min --every 2min \
    --show tank.volume,tank.outflow
```

## Declare an observation

A named observation gives a reader a stable name for a result. This [program](tests/data/observe/basic.quad) declares a Boolean field and its inverse.

```quad
#Flag: #Phenomenon & { active:bool, inverse:bool, law: .inverse == !.active }
#Active: #Observe & { path:"flag.active" }
flag: #Flag
signal: #Active
opposite: #Observe & {path: "flag.inverse"}
```

The input below sets `flag.active` at one second. Both results change, even though the input names only one field.

```sh
build/quad run tests/data/observe/basic.quad --changes \
    --until 2s --every 1s --set flag.active=true@1s
```

The initial snapshot reports both values as unknown. At one second, the runtime withdraws the unknown answers and publishes `signal=true` and `opposite=false`.
At two seconds it publishes an empty revision. A reader can apply each `-` and `+` row without rereading the world.

## Observe a history

A program declares what a reader wants to know and which inputs count as evidence.
The reader can subscribe to changes, ask for the possible combinations of several fields or correct a past reading.

In [the history example](examples/observation-history.quad), a register holds the latest input and a second register holds the previous one.
The [trace](examples/observation-history.trace) omits the input at tick 2 and supplies a one at tick 5.
The latest bit is one, but the previous bit could be zero or one.

```sh
build/quad explain examples/observation-history.quad
build/quad run examples/observation-history.quad --trace examples/observation-history.trace --verify
make -s observer-example
```

The [C client](examples/observer.c) reconstructs the answers from signed changes. Its last two lines show the effect of the late reading.

```text
revision=3 time=5 answers=a revised=0
revision=4 time=5 answers=8 revised=2
```

In an answer mask, each set bit represents one possible pair. The client prints the mask in hexadecimal.
Mask `a` permits pairs `(1,0)` and `(1,1)` in `(latest, previous)` order.
The late reading establishes that the input at tick 2 was one. Only `(1,1)` remains.
Both dated answers change, and the clock stays at tick 5.

## Choose a command

| Task | Command |
| --- | --- |
| Check the source and its types | `build/quad check FILE...` |
| Inspect cells, ports, compiled laws and dependencies | `build/quad ir FILE...` |
| Inspect the causes of an answer, recovery bounds and counterexamples | `build/quad explain FILE... [--observe NAMES]` |
| Inspect transfers of conserved quantities | `build/quad transfers FILE...` |
| Read a settled world or sample a run | `build/quad run FILE... [--until TIME] [--every TIME]` |
| Follow named observations | `build/quad run FILE... --observe NAMES --changes` |
| Filter a finite transition relation | `build/quad run FILE... --joint [--from X] [--input C] [--to Y]` |
| Process observations and commands in order | `build/quad run FILE... --trace FILE --verify` |
| Commit a sequence of authorized choices | `build/quad run FILE... --commit FILE --verify` |

### Run options

| Task | Options |
| --- | --- |
| Schedule a physical input or model switch | `--set CELL=VALUE@TIME`, `--switch OWNER=MODEL@TIME` |
| Control a world run | `--seed N`, `--group`, `--laws`, `--check-kernels` |
| Select results | `--show PATHS` for cells, `--observe NAMES` for observations |
| Compare signed delivery | `--changes` for dependency tracking, `--scan` for a full reread |
| Choose a trace policy | `--policy continuous`, `incremental`, `deferred`, `composed`, `fidelity` or `auto`, depending on the program |
| Limit recovery work or request parallel execution | `--promotion-budget N` with a replay or model policy, `--workers N` for up to 16 workers |
| Check a trace or journal | `--verify` checks results, `--quiet` prints summary output only |

See the [command reference](docs/cli.md) for compatible options, trace formats, defaults and worked examples.
The [example catalogue](examples/README.md) covers quantities, interactions, reactions, model switches and complete simulations.

## How the pieces fit

- **Structure and change.** Typed feature structures are records whose fields can share values. Unification combines compatible constraints.
  The evaluator tracks support counts, signed withdrawals, recursive joins and changes between boundaries.
- **Time and authority.** Each world has one clock. A prediction identifies the assumptions that permit an advance.
  A declared authority can choose a legal successor and publish an entire batch atomically.
- **Detail and recovery.** The compiler checks when retained commands and readings determine a requested answer.
  A finite trace defaults to incremental evaluation on one worker. Policies can replay history, evaluate connected groups or switch certified models.
- **Specialized laws.** Affine Boolean equations, wrapping 32-bit recurrences and physical intervals have distinct arithmetic contracts.
  A mixed program can feed a quantity predicate to a finite command and publish correlated results at the same boundary.

The [observation guide](docs/observations.md#source-declarations) lists the source declarations for these contracts.
The [production guide](docs/production.md) maps each contract to the public C API, limits and fallback behavior.
[Measured costs](docs/reports/production-performance.md) show when replay, switching and workers help or cost more.

## Use the C library

`make all` builds `build/libquad.a`, `build/libquadkernels.a`, `build/quad` and `build/test`.
Include the [public headers](include/quad/) and link the libraries after the client source or object files.

```sh
cc -std=c11 -D_POSIX_C_SOURCE=200809L -Iinclude examples/observer.c \
    build/libquad.a -pthread -lm -o build/history-client
build/history-client
```

A client that uses the standard kernels links `build/libquadkernels.a` before `build/libquad.a`.
The [API guide](docs/production.md#public-interfaces) lists the headers by task.

## Test and explore

| Command | Scope |
| --- | --- |
| `make -j6 production-test` | C tests, CLI examples, replay, compatibility and short benchmark checks |
| `make -j6 test` | Production tests and research suites |
| `make standalone-test` | Production suite in an archive of committed `HEAD` without `proto/` |
| `make -j6 precision` | All 65,536 controlled cubic laws in both evaluators |

Use `make asan` and `make tsan` for sanitizer checks.
Run `make serial-bench`, `make production-bench` or `make profile-bench` for costs.
The [build and test guide](docs/build.md) covers regression checks, measurement controls and focused experiments.
The [research index](RESEARCH.md) links the proofs and counterexamples. Use `make plan-demo` to try the separate research executable `build/quad-plan`.
The [design document](quadrilateral-design.md) and [decision records](docs/adr/) explain the model and implementation choices.
