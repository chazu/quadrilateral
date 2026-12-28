# 1. Compositional planning

Run `make plan` for the research evaluator. Use the [coupled program](examples/coupled.quad) to inspect its groups.
For production, see [connected finite components](../../docs/observations.md#connected-finite-components).
The `quad` command takes `--trace FILE --policy composed` and reports a reason when the program requires joint evaluation.

```sh
p=proto/plan/examples
build/quad-plan explain "$p/coupled.quad"
build/quad-plan run "$p/coupled.quad" "$p/coupled.trace" --policy composed --verify --decisions
make components-bench
```

[The compiler and evaluator](compose.c) use the existing finite relation. They require a deterministic total transition, a known initial state and no external readings for a split. Otherwise the composed policy delegates to the joint observer and `explain` gives the reason. This preserves alternatives in [the correlation example](examples/correlation.quad). Independently choosing its two bits could invent a tuple.

## Exact split

Compute the support of each requested bit and each next coordinate by flipping one current coordinate at a time. Start with all possible future requests. Follow next-state dependencies backward to closure. A coordinate outside that closure cannot change any future answer by induction. Group the remaining registers by phenomenon. Collapse strongly connected groups into one simultaneous update. The [swap](examples/feedback.quad) needs both old values. Updating either side in place first would copy one old bit twice.

For each sender and receiver, group sender states that give identical receiver updates for every setting of the other coordinates and command. This is the smallest context-independent message alphabet for that receiver's entire retained update. Any merged pair that fails the test has a distinguishing context. Substituting representatives one sender at a time proves sufficiency. Restricted reachable contexts or weaker questions may admit smaller alphabets.

The coupled example has four source states and only two necessary messages per receiver. The receiver needs agreement between two bits. Its own next value also depends on an independent command. The latch can retain a difference forever, so the whole-plan replay method refuses this program.

## Execution

For each group compute the earliest step when all fine state pairs under common commands agree on its coordinates. This uses whole-network commands and preserves the history of upstream signals. Defer a group only within its own bound and the declared history capacity. Pin all ancestors of live groups. Execute consumers before their suppliers, so every consumer sees the previous boundary. A changed message marks the corresponding lane for the next tick. Unchanged messages, inputs and self effects permit skipping a lane.

Reconstruct missing requested coordinates from the shared command suffix. One replay at the longest required depth serves all requested cold groups on that lane. A newly live group recovers before the current step. The reference evaluates the complete joint relation continuously. Only the physical plan changes.

## Evidence

`make plan-test` checks typed port classes, mixed methods, feedback and fallback. Another test generates 256 four-bit networks with varying ownership and feedback. All 32,768 revisions matched an independent flat array. In 3,594 steps some groups remained live while others used replay.

`make components-bench` uses 4,096 lanes, an alternating default and one moving exception for 512 steps. Each method verifies every tuple and difference before seven rotating trials. Initial medians on Darwin arm64 with Apple Clang 21 at `-O2`, in microseconds per revision, include scheduling, propagation and a checksum of the differences.

| Lanes requested | Continuous | Incremental | Whole auto | Composed |
|---:|---:|---:|---:|---:|
| 3 | 3.889 | 4.232 | 4.214 | 0.263 |
| 4,096 | 26.530 | 27.086 | 26.809 | 46.228 |

Sparse demand required 22,003 component or replay lookups versus 2,097,152 whole updates. The units differ. The composed payload reached 9,264 bytes compared with 4,096 for continuous execution. Setup and the producer are outside the timer. The finite compiler still enumerates joint states. The composed policy makes a local decision per group, but choosing it over the whole-plan selector remains explicit.
