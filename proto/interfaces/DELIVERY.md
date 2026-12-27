# Which revision does a reader know?

A first-class observation needs a sampling boundary and a delivery contract in addition to a typed query. An epoch orders world changes along one execution. A subscription revision orders one reader's samples, including empty differences. Valid time can stay fixed across both and can move backward on restore.

Run `make delivery`. [The experiment](delivery.c) uses [three declared keys](delivery.quad), two independent readers and one world. It extends the [original observer](../observations/README.md#2-what-is-a-first-class-observation) in the prototype.

## Sufficient information

Record the last sampled epoch and the greatest epoch of any discarded change. Keep logging continuous and report every restore. Sample only at successfully settled boundaries. The host must account for every change that can affect the query, including structural facts outside the base log.

1. If an unseen entry could have expired, read every demanded key. Do this on restore or loss of log continuity too.
2. Otherwise find the first retained entry strictly after the sampled epoch. Invalidate every dependent key, including those affected by guards and demand changes.
3. Publish the consolidated difference from the last sample, tagged with the subscription, plan, previous and next revisions and valid time. Advance the revision even for an empty difference.

Under complete dependencies, every unchanged retained key outside the invalidation set has the same value. Reading the rest reconstructs the new view. Trimming only consumed entries preserves every required invalidation, even when their array indices change. The implementation finds the cut by binary search. Conservative rereading can cost more when consumers lag.

Apply a frame only to its named predecessor. The replica checks the subscription identifier, plan, revision, key order, payload types, old values and resulting membership before installing the new view. Initialize the replica from the stream's view. A reread at the producer still emits a difference against that producer's prior view. A consumer missing a frame needs the missing differences or a replacement snapshot.

## Counterexamples

- A reader consumes a log of length one. The host discards it and writes one new fact. The length is again one. An index cursor can skip the new fact. The epoch cut detects it.
- If the host discards an unseen change and reports no cut, the log can be empty with a stale cached value. The executable control reproduces this failure.
- Restoring a snapshot and changing another input can return to the same epoch at the same time. Treating the epoch as a globally unique version produces a stale result. A signalled restore repairs it.
- Two subscriptions on the same plan can share revision numbers. Their frames are not interchangeable. The previous prototype accepted a matching predecessor without checking the subscription. The current reader rejects cross-delivery even on the first frame.
- An unchanged endpoint cannot tell a subscriber how many events occurred between samples. A consumer that needs each transition must subscribe at each relevant boundary or receive an explicit event trace.

## Evidence and scope

The fast reader received 4,119 frames. The slower reader received 391. Both matched independent reads of the three truth values at every sample, including changes of demand, compaction and restoration. There were 8,079 changed keys and 296 empty frames. The readers performed 98 and 374 full rereads respectively. Invalid payloads, repeated frames and delivery past an empty revision failed before mutation. The original 496-revision test still used 619 reads and observed 442 changed keys.

The subscription identifier is local to this single-threaded harness. Frames borrow the immutable plan and names. The protocol assumes a truthful producer. A plausible omitted change is not generally detectable by the consumer. Silence cannot establish freshness without an expected revision or another liveness signal.

## Is invalidation worth its cost?

Run `make cost-bench`. [The experiment](cost.c) uses [32 declared Boolean inputs and 32 outputs](cost.quad). Each output reads a port and computes its negation. One wiring gives each output an independent input. Another connects all outputs to the same input. Each write rotates one base through false, true and unknown.

Compare full sampling without change logging to dependency-based sampling with logging. Run each with ordinary name resolution and with cached cell identifiers. The latter resolves stable Boolean paths once per subscription. It also maps log cells back to the IR by index. Model-dependent reads still use current bindings. The quantity and compaction tests exercise the indexed path too.

The test checks 32 values after every revision in 16 combinations of workload and evaluator. Timed runs also compare counts and a checksum of changed keys and values. Time includes advancing the world, writing inputs through the host API, settling, sampling, applying the frame and discarding consumed log entries. It excludes compilation, subscription, the separate oracle pass and transport outside the process.

Median microseconds per revision on Darwin arm64, Apple Clang 21 at `-O2`. Each of three runs rotates method order over seven trials. Each trial warms 64 revisions and measures 1,024. Entries are medians of the three medians.

| Writes | Changed outputs | Full by name | Log by name | Full by cell | Log by cell |
|---:|---:|---:|---:|---:|---:|
| 1 | 1 | 9.482 | 1.068 | 0.970 | 0.724 |
| 8 | 8 | 11.450 | 5.353 | 2.899 | 2.688 |
| 32 | 32 | 17.705 | 19.851 | 9.203 | 9.275 |
| 1 | 32 | 11.161 | 11.174 | 2.811 | 2.822 |

With names, skipping reads looks very profitable. Resolving names once removes much of that advantage. With one changed output, the indexed log still reduced total time by about 25 percent relative to the indexed scan. With all outputs changing the indexed methods were close. Even one write can affect every output. Choose by the cost of resolving and reading the affected values, not just the number of base writes. These times use one small graph and an in-process reader.
