# Production observation costs

Use one worker first. A change to the representation can save more work than adding threads.
Keep a fixed incremental plan when demand repeatedly widens. A bounded recovery proof alone gives no latency guarantee.

## Reproduce the comparisons

```sh
make -s all
make -s production-bench >build/repeat.csv
awk -f tests/compare-bench.awk docs/reports/production-scale.csv build/repeat.csv
make -s profile-bench >build/profiles.csv
```

The [scale run](production-scale.csv) used an Apple M3, Darwin arm64, Apple Clang 21, C11 and `-O2`.
The measurements use commit `6cbec09`. Two clean runs agree on the deterministic columns for all 166 configurations.
The [independent-state control](production-control.csv) uses commit `f761bd8`. Each lane retains its own live state when the policy requires one.
The [profile measurements](production-profiles.csv) cover independent contracts. The [scalar baseline](production-serial.csv) measures ordinary world subscriptions.

The [generator](../../tools/plan_workload.c) reproduces 18 research cases with 128 commands each.
Each method receives the same decoded requests. There are 166 configurations, including two fixed packed controls on the fidelity case.
The [independent evaluator](../../tools/plan_oracle.c) enumerates all assignments of up to 16 Boolean cells and binds the table once.
It checks every selected answer before timing and all detailed states for the continuous and packed controls.
Every other method must also match the ordered signed lane and rule changes of the continuous control.
The [driver](../../tools/plan_bench.c) checks a digest of every delivered row on each timed trial.
The test suite corrupts an expected answer, a digest and a work count to check detection.

Five trials rotate execution order. The CSV reports median setup and elapsed time. Mean revision time divides that median by the request count.
Percentiles use nearest ranks across all five trials. Timing includes validation, computation, coordination, ordered delivery, client checksum and clock reads.
It excludes generation, compilation, verification, setup, printing and teardown.
The comparison script requires the same build layout. It ignores times and late requests. It checks operation counts, memory, request shapes, delivery counts and digests.

## State sharing and demand

Each entry gives microseconds per revision with one worker.
The two rightmost columns compare automatic selection in the independent-state control and the build that can share identical lane states.
The continuous and incremental columns use the same build as the sharing policy.

| Workload | Lanes | Continuous | Incremental | Auto, independent | Auto, sharing eligible |
| --- | ---: | ---: | ---: | ---: | ---: |
| Persistent, sparse demand | 262144 | 627.99 | 0.34 | 557.69 | 0.33 |
| Shift, three lanes | 65536 | 156.97 | 0.13 | 0.17 | 0.17 |
| Shift, all lanes | 65536 | 502.14 | 305.20 | 488.42 | 304.92 |
| Clustered updates | 65536 | 325.21 | 15.06 | 345.36 | 16.25 |
| Scattered updates | 65536 | 346.88 | 20.22 | 372.74 | 21.61 |
| Dense updates | 65536 | 373.73 | 392.09 | 192.35 | 191.06 |
| Same inputs, different encoding | 65536 | 375.39 | 393.32 | 191.38 | 191.14 |
| Repeated widening | 65536 | 219.66 | 74.34 | 190.80 | 202.22 |
| Shared readings | 65536 | 196.87 | 201.14 | 0.18 | 0.18 |
| Coupled, three lanes | 65536 | 159.13 | 0.14 | 139.33 | 0.14 |
| Global rules | 8192 | 79.77 | 56.14 | 78.64 | 56.71 |
| Changing fidelity | 8192 | 15.86 | 16.55 | 52.72 | 51.52 |

The persistent case starts every lane in the same state. A changing default and one exception per tick leave at most 128 exceptional lanes.
The automatic policy made 8,384 transitions instead of 33,554,432. A longer trace can accumulate many more exceptions.
The packed and dense controls allocate different amounts of memory. Each build has its own set of trials.
Use within-run controls and work counts when interpreting differences. Very short timings approach clock resolution.

A hidden bit toggles in the shift case. A test for an unchanged whole state cannot skip it.
Advancing the common state once preserves the hidden bit. Clustered and scattered traces both changed 130,048 decoded inputs and required 259,200 transition visits.
Clustering touched 1,024 logical blocks of 64 lanes. Scattering touched 65,536. The timings give limited evidence about locality.
The dense and reencoded traces each supplied 4,194,304 exceptions. They changed 8,323,072 and zero inputs respectively.
Decoding and storing the input still cost time even when only three lanes needed replay.

## Latency and memory

Eight automatic promotions on repeated widening had a worst time of 1,640.54 µs.
The p99 was 1,554.92 µs, against 451.83 µs for fixed incremental execution.
Automatic selection exceeds 1 ms on 80 of 725 requests with one worker and none with four workers.
The fixed serial incremental policy missed no time targets. Its peak storage exceeded 1 MiB at 40 of the 145 boundaries.
These targets describe this experiment. They do not configure the planner.

The automatic fidelity case used 11,352 peak bytes against 132,136 continuously.
The 16 promotions and dense bit operations lost time. The composed plan lost time on the sparse coupled case, too.
Four continuous workers reduced the largest persistent update from 627.99 to 179.01 µs.
They increased the 256-lane cost from 0.79 to 6.96 µs.
Four automatic workers averaged 87.13 µs per global rule revision. One worker averaged 56.71 µs.
The four-worker preflight averaged 15.60 µs of worker waits and 0.78 µs for serial consolidation and rules.
Constructing the ordered changes took 16.70 µs per revision.

The [accounting build](../../tools/bench_meter.c) measures allocation requests separately. Each monitor must return to zero after release.
Its measured live bytes must equal `qp_memory` after every request.
Retained bytes are the maximum after publication. Transient bytes are the maximum difference between a request's peak and its final live bytes.
Peak bytes are the largest simultaneous allocation total. These separate maxima need not add.
The memory target counts peak bytes once per request. The time target counts each trial.
The CSV reports the rule indexes and extra thread stack reservations separately. Neither enters the monitor budget.
The global join program has 2,664 bytes of indexes. Four workers reserve another 1,572,864 bytes of stacks here.
The counts exclude the immutable IR, caller inputs, allocator metadata, verifier and other process memory.

Work counts table visits and representation writes. Validation calls, rule probes and delivered changes have separate columns.
The largest promotion work and longest promotion time need not occur on the same request.
A work reserve can veto a plan. It cannot predict scheduling delays or the size of a client's answer.

## Other evaluation contracts

The [profile driver](../../tools/profile_bench.c) checks 128 requests for each method before timing.
Its results compare only the outputs requested within each family.
The affine observers report free dimensions, the target and any unique state. The equation method counts input rows. The generator method counts points and directions.
The complete chain averaged 2.90 µs with elimination and 0.16 µs with generators.
With omissions, the means were 2.48 and 0.29 µs. The two representations occupy 1,928 and 520 bytes.

The 4,096-site word ring checked each request against the source equality.
A closed total took no site updates or scans. One point required 14,663 evaluations across the trace, against 524,288 continuously.
Repeated changes between points and full demand gave a mean of 48.62 µs automatically and 64.23 µs continuously.
The automatic p99 rose to 777.71 µs against 105.79 µs continuously. The worst promotion took 797.13 µs.
On 17 sites, the 63-step replay averaged 0.97 µs against 0.35 µs continuously.
The automatic method kept the vector after the initial restoration. Its mean was 0.38 µs.

The clock fixture checks the range and crossing verdict at each requested endpoint, then measures zero at that tick.
It retains no editable history. Single-tick execution made 4,096 boundary calls for 128 gaps of 32 ticks.
Direct world advancement and checked predictions each made 128 advances. The means were 1.54, 0.07 and 0.11 µs respectively.
Use a prediction when a client needs its conditional guarantee. The end results agree. The internal boundary counts and histories differ.
The profile storage columns cover each observer, ring session or timeline schedule. They exclude the enclosing world and verifier.
