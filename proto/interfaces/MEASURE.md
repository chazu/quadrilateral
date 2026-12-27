# Which value did the observer request?

Two readers of the same quantity can report different changes. A display that rounds to whole quanta can miss changes in a computed field. An 18-digit reader can also miss changes in a large fixed integer. Neither projection universally subsumes the other.

Run `make measure`. [The declarations](measure.quad) specialize ordinary feature structures. The [prototype](../observations/watch.c) compiles the requests against the world IR. `quanta` requests the closed interval of whole quanta returned by `qw_get`. `decimal` requests the interval from `qw_get_dec`. Both require the declared quantity kind. The plan supplies the unit and scale. The replica keeps the actual endpoints. An unbounded interval is a present value, distinct from a missing row.

## Dependency test

Resolve named cells, aliases and one connected port followed by an active-model port. For a switchable port, check the type in every model. Start the dependency search with all possible targets and the model guard. Follow every propagator capable of narrowing a selected cell, adding its operands and model guard until stable. This can inspect an inactive alternative unnecessarily. Dropping that alternative permanently would miss a later switch.

Each change contains typed old and new values. Equality compares symbols by content, fixed endpoints as integers and decimal endpoints in their normal form. The receiver checks tags and interval validity before installation. This gives a changelog of **settled domains**. A nonempty domain can still lack a joint witness, as the [composition experiment](COMPOSITION.md) shows.

## Counterexamples and evidence

1. A model switch changes the selected input from 1 to 2 with no base write. The computed field divides by four. Both coarse answers are [0,1]. The decimal answer changes from 0.25 to 0.5. The model name and binding also change.
2. Two consecutive stored values 10¹⁸+1 and 10¹⁸+2 give different exact quanta. Both decimal enclosures are [10¹⁸,10¹⁸+10]. A decimal-only subscriber misses the replacement.

[The checker](measure.c) computes expectations from separate inputs, signed integer rounding and exact quarters. It checks direct and connected paths, an inactive alias, each signed difference and a replica. It varies intervals, unknown truth, switches and every subset of ten keys. It rejects five malformed requests and tests invalid payloads before accepting each numeric update.

All 3,986 revisions matched. They contained 23,303 changes. The plan read 18,470 values against 29,620 requested values in a complete reread. Among retained pairs of keys, 334 changes to the computed decimal left its whole interval unchanged. On the large integers, 80 changes to the stored value left the decimal interval unchanged.

On this arm64 build the local fixed-capacity view occupies 1,320 bytes and a frame occupies 2,880 bytes. Those sizes include space for all 32 keys even in an empty frame. They exclude borrowed source data. They are not wire sizes.

## Cost check

The changed value representation also affects existing workloads. These are fresh median microseconds per revision on Darwin arm64, Apple Clang 21 at `-O2`. See the linked protocols for included work. They compare policies within each run. They do not isolate the cost of the representation change.

| Workload at 16,384 sites | Continuous | Alternative | Cost |
|---|---:|---|---:|
| [Affine](../observations/DYNAMIC.md), audit once per 65 commands | 1.401 | Compose | 0.333 |
| [Nonlinear](../observations/NONLINEAR.md), point every command, gain two | 2.840 | Local | 0.765 |
| Same point, fixed location only | 2.840 | Strip | 0.452 |
| [Moving](../observations/MOVING.md), 16 clustered readers | 5.484 | Automatic | 4.104 |
| Moving, 32 spread readers | 9.885 | Automatic | 12.508 |

Run `make dynamic-bench`, `make nonlinear-bench` and `make moving-bench` to repeat. The last row is a cost reversal despite fewer cell updates. Do not equate a reduction in reads or arithmetic with an end-to-end speedup.
