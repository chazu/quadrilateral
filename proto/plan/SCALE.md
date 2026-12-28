# Scaling the research observation planner

The 164 configurations here use `build/quad-plan`.
See [production costs](../../docs/reports/production-performance.md) for the 166 configurations that use `libquad` and the production policies.

**Choose the cheapest certified serial method first.** A large independent update can benefit from workers. A small query can cost less than the barrier alone. Recovery introduces delays that a throughput average can hide.

[Milestone 7](../../docs/milestones.md#7-scalability-and-production-evaluation) covers the finite observation path, including composed groups, typed rules, readings and representation changes. The [parallel proof](PARALLEL.md) states the independence requirement. These measurements do not include numerical profiles, authoritative snapshots or external delivery.

## Reproduce the comparison

```sh
make plan-test
make scale-bench
build/quad-plan scale proto/plan/examples/shift.quad proto/plan/examples/switch.trace --workers 4 --budget-us 1000 --budget-bytes 1048576
```

The [generator](scale-bench.sh) ran 18 workloads of 128 steps each. The [recorded run](scale-results.txt) contains 164 method and worker combinations. It used an eight-core Apple M3, Darwin arm64, Apple Clang 21 and `-O2`. Each comparison used the same parsed trace for every method.

The [harness](scale.c) checked the continuous control against independent grounding of the declared laws. It compared every other method with the verified control before timing. It checked every revision, requested view, signed tuple, derived change and their order. The fidelity runs also checked the unrequested detailed state. The harness omitted deferred execution without a certificate and component splits without an eligible law.

Five trials rotated execution order. Setup includes engine creation and thread creation. The repeated interval includes validation, partitioning, scheduling, evaluation, barriers, rule processing and a checksum over each delivered change. It includes two clock reads per request and latency bookkeeping. Compilation, parsing, verification, printing and teardown run outside that interval. The output reports the first three separately. The clock on this host has approximately 42 ns resolution. Differences between very short timings can fall below it.

`mean_us` divides the median total elapsed time by the number of revisions. The latency percentiles use nearest ranks over all five trials. They measure individual requests. They include changes of demand and the first request. The maxima depend on scheduling. No values are hard deadlines.

### Repeatability

A second run from a clean archive reproduced all 164 configurations. The [comparison](tests/compare-scale.awk) checks workload counts, work, storage, promotions and signed output counts. It excludes durations and missed time targets. Compare allocation sizes only on builds with the same layout. The checker also rejected a deliberately altered work count.

```sh
make plan
sh proto/plan/scale-bench.sh >build/repeated.txt
awk -f proto/plan/tests/compare-scale.awk proto/plan/scale-results.txt build/repeated.txt
```

## Size and parallelism

A persistent bit cannot recover from a bounded command suffix. A changing default updates the population while a reader watches three lanes. Both controls perform exactly 128 transitions per lane. Times are microseconds.

| Lanes | Serial continuous | Four continuous workers | Serial p99 | Four workers p99 | Four workers setup |
|---:|---:|---:|---:|---:|---:|
| 256 | 0.344 | 8.927 | 0.417 | 20.625 | 20.958 |
| 8,192 | 7.857 | 13.132 | 8.875 | 30.750 | 25.875 |
| 65,536 | 59.632 | 39.617 | 64.125 | 56.959 | 31.917 |
| 262,144 | 236.159 | 80.393 | 271.459 | 129.792 | 33.500 |

The largest case improved by 2.94 times. Setup rose from 4.417 to 33.500 µs. Tracked engine storage grew from 262,928 to 288,208 bytes. The crossover lies between the two middle sizes for this measured trace. Other access patterns change the decision.

## Demand, locality and coupling

The following comparisons use 65,536 lanes. Times give microseconds per revision for one worker.

| Workload | Continuous | Incremental | Deferred | Composed | Automatic |
|---|---:|---:|---:|---:|---:|
| Shift, three readers | 61.629 | 63.252 | 0.092 | 0.087 | 0.091 |
| Shift, all readers | 456.903 | 456.661 | 768.661 | 691.783 | 460.884 |
| Shift, clustered edits | 262.040 | 22.917 | 2180.952 | 351.203 | 23.618 |
| Shift, scattered edits | 281.338 | 23.772 | 2190.436 | 363.818 | 25.368 |
| Shift, dense changes | 116.471 | 116.937 | 89.358 | 30.845 | 89.667 |
| Same input, new encoding | 119.994 | 130.259 | 91.745 | 32.292 | 91.928 |
| Coupled, three readers | 59.860 | 61.151 | unavailable | 7.253 | 60.948 |
| Coupled, all readers | 449.053 | 454.063 | unavailable | 710.426 | 449.494 |

The automatic shift reader needed 1,143 replay lookups and a 72-byte log for sparse demand. Continuous execution made 8,388,608 transitions. With broad demand, deferred execution instead made 24,969,216 lookups. Four workers needed at least 14.511 µs per sparse revision on this run.

In the locality pair, the generator transposes the same edits. Both cases changed 130,048 inputs after the first step. They both used 387,584 incremental transitions. The clustered requests touched 1,024 blocks of 64 lane indices across the trace. The scattered requests touched 65,536 blocks. The modest timing difference gives weak evidence for a locality advantage. These are logical blocks. The test does not measure cache misses.

A default and 32,768 exceptions can change all inputs or leave every input unchanged. The paired traces contain 4,194,304 exceptions each. Their decoded vectors differ from the preceding vectors at 8,323,072 and zero positions respectively. Both still pay for input processing. Exception count alone cannot identify the work worth skipping.

The coupled case retains an irreversible latch. Composed execution can defer its other groups. With sparse reads, the composed p99 reached 220.167 µs versus 67.875 µs for continuous execution. Broad demand reverses the throughput advantage. With global joins at 8,192 lanes, four automatic workers took 168.159 µs versus 197.728 µs serially. Rule evaluation still requires coordination.

## Promotion and budgets

The demand-change case widens from three readers to every lane eight times. Automatic serial execution reduced work from 8,388,608 to 4,195,087 operations. It averaged 123.728 µs versus 136.803 µs continuously. The p99 increased from 468.459 to 869.917 µs. A promotion needed 196,608 lookups and the slowest took 933.250 µs. Four automatic workers averaged 89.678 µs with a 505.375 µs p99.

At 8,192 lanes, repeated changes of representation cost 26.085 µs serially versus 6.127 µs continuously. The packed policy peaked at 7,242 payload bytes versus 8,192 bytes. The smaller vector did not repay the switching work.

`late` counts requests over the illustrative 1 ms target across all trials. `over_bytes` counts revisions over the 1 MiB target during one verification pass. Both targets report observations without changing admission. The broad continuous shift trace exceeded the time target once in 645 samples. All 129 revisions exceeded the storage target. The sparse automatic trace exceeded neither.

Work counts transitions, map operations, validation and replay lookups. The units omit packing, hashing, scheduling, joins and delivery. Promotions count revisions that materialize a vector or reconstruct a richer representation, including initial demand. The promotion columns give the largest work and elapsed time of those revisions. They need not occur together.

Payload includes live state, dirty bits and replay storage. Engine bytes add views, delivery capacity, rule state, worker records, private model copies and rebasing buffers. Measurements use revision boundaries and include both vectors during a representation change. Parallel changes use a conservative sum of the worker peaks. They exclude other temporary buffers, thread stacks, immutable shared tables, input traces, the verifier and allocator overhead. This is a storage comparison. It cannot enforce a process memory limit.

## Adoption decision

1. Retain continuous and incremental execution as controls. Select replay only with a recovery certificate and explicit capacity.
2. Keep component splitting selectable for sparse coupled demand. Compare it against whole evaluation when the reader widens.
3. Require a promotion budget before discarding detail. Treat input locality and actual input changes as separate signals.
4. Use workers only for sufficiently expensive independent partitions. Preserve ordered output and the global rule barrier.
5. Request [automatic fidelity](../../docs/observations.md#automatic-selection) or [authoritative replay](../../docs/observations.md#authority-over-a-successor) explicitly. The measurements cover local execution.
