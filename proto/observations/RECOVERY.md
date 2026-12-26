# Recovering detail from observation history

An observer can identify hidden state even when the underlying dynamics preserve every bit of the past. A two-bit rotation is the smallest example here. The visible bit reveals one half of the state. The next visible bit reveals the other half. Commands alone will never distinguish two unknown initial states. This experiment asks how often recorded evidence makes that difference, what an exact replica costs, and which parts can be expressed as typed feature structures.

Run `make recovery` for the checks and `make recovery-bench` to add replica timings. The checks run under `make test`. This is a research harness. It does not change production compiler semantics.

## 1. Generalization beyond deterministic arithmetic

Consider any finite transition relation R(x,u,y) and a readout O(x). A length h log contains h commands. An observed log also contains the h+1 readings from the start through the end. Recovery means the final state is unique for **every realizable log**, with no initial knowledge beyond that log. This is a worst-case guarantee about current state. It says nothing about reconstructing a unique past or predicting future branch choices.

Form all ordered pairs of initial states, restricting them to equal readings if observed. To advance one layer, follow every pair of rows that share a command and, when observed, agree on both readings. Collect all successor pairs. The resulting set after h layers consists exactly of the endpoints of two paths with a common log. Induct on h by removing or appending the last pair of rows.

The initial set contains its own image. The image operation preserves inclusion, so the sets descend. The first diagonal-only layer gives the minimum recovery horizon. If a layer repeats with an off-diagonal pair, no finite bound exists. At most n² strict decreases are possible for n states. **Keep diagonal pairs.** In a branching system the same state can have two successors with identical readings. Dropping diagonals would miss the split. The relation must stay fixed over the certified window.

[recovery.c](recovery.c) compares the result with a separate powerset observer. It advances each candidate set by each command, partitions by reading and checks for remaining ambiguity. Keeping all nonempty subsets preserves the answer since a subset cannot introduce a new ambiguity under the same evidence. The two algorithms agreed on all 366,370 horizon queries, including impossibility and minimum finite depth.

| Exhaustive family | Laws | Commands suffice | Commands and readings suffice | Newly recoverable | Already finite, shorter |
|---|---:|---:|---:|---:|---:|
| Four states, two commands, deterministic | 65,536 | 1,840 | 35,712 | 33,872 | 1,632 |
| Three states, two commands, any nonempty successor set | 117,649 | 117 | 7,245 | 7,128 | 88 |

The first family has 4⁸ functions. The second has 7⁶ relations and includes deterministic cases. The fixed readout partitions the states as {0,1} and {2,3} or {2}. Maximum finite depths were 3 and 2 in the first family, 2 and 2 in the second, respectively without and with observations. Different state counts and partitions confound a direct estimate of the effect of branching. These percentages describe enumerated families, not an expected success rate in simulations.

The result generalizes the earlier [inferred replay bounds](INFERENCE.md) in a different direction. It handles arbitrary finite tables and nondeterminism. It depends on an external source for actual readings when commands alone fail. An evaluator cannot discard the world and then expect it to supply the evidence needed for its own reconstruction.

## 2. Practical limits of refinement

[trace_cost.c](trace_cost.c) uses 16,384 lanes, each a cyclic 32-bit register. Rotate left one place and toggle the new low bit by the lane's command. Publish only the high bit. Every fixed command is invertible. With 31 commands and 32 consecutive readings the current word is exact. Each old high bit passes to the low position with a known toggle and then shifts upward. With one fewer reading, two initial words differing only in the unseen bit still agree on every answer. This bound is tight.

The passive replica consumes a packed change mask per tick against a known Boolean baseline. Each set bit means retract the old truth and insert its opposite. It overwrites the previous high-bit plane with the new low bits and stores the current high bits in the next plane. It refuses duplicate and skipped revisions. After a skipped update it needs a fresh public snapshot and 31 further advances. Tests compare every lane at every eligible tick, including after recovery. A consumer must also check freshness against the requested revision. Loss of a final packet cannot be detected from silence alone.

Two controls start from the actual full state. One continuously updates ordinary words. The other stores all bits transposed into planes and rotates by changing the index and applying the input mask. The latter needs no public observations. All three use **65,536 bytes of state payload**, excluding counters and inputs. All 2^(32 × 16,384) final states remain possible across histories for fixed commands. An always-ready replica answering arbitrary full-state requests without further external storage consequently needs at least that many bits of information in the exponent, namely 524,288 bits.

### Measured microseconds per tick

| Requested lanes | Full words | Observation history | Full bit planes |
|---:|---:|---:|---:|
| 1 | 14.943 | 0.257 | 0.152 |
| 16 | 14.525 | 0.809 | 0.704 |
| 64 | 16.572 | 2.648 | 2.626 |
| 128 | 18.295 | 5.089 | 5.375 |
| 256 | 15.734 | 10.335 | 9.813 |
| 512 | 15.881 | 20.210 | 24.755 |
| 1,024 | 16.745 | 54.077 | 39.481 |
| 4,096 | 19.704 | 195.683 | 200.393 |
| 16,384 | 28.421 | 801.864 | 795.250 |

Linux x86-64, GCC 14.2, -O2. Median of three runs, each the median of seven trials rotating method order. Each trial warms 32 ticks and times 160. A changing strided permutation selects distinct lanes. Each timed method produces the same weighted checksum. The benchmark excludes producer work, transport, initialization and transposition. The passive path assumes an existing stream of 2,048 bytes of changes per tick in addition to 2,048 bytes of commands. The controls only require the commands.

Observation history beat full words through 128 requests in every run. At 256 it won twice. At 512 it lost all three. Full planes were competitive with history even for sparse requests. Thus the evidence supports exact reconstruction without an initial fine snapshot. Most of the speed difference is explained by layout. Broad refinement is expensive with repeated single-lane extraction. A bulk transpose could move the crossover. No universal threshold or end-to-end simulation speedup follows.

## 3. Typed feature structures as a common model

[recovery.quad](recovery.quad) declares candidate transitions, two trajectories sharing a command, an observed subtype additionally sharing both public readings, and signed membership changes. The experiment actually runs the Quad unifier on the two trajectory patterns and all 32 × 32 ordered row pairs. It checks every compatibility result against independent field comparisons. The resulting masks determine graph edges. Unification also selects insertion or retraction for each typed notice.

A relation edit updates both orientations of each affected join and the self-pair exactly once. The runtime counts supporting commands. Removing one of two supports leaves an edge live. After each batch the whole graph is compared with a fresh count and the horizon is recomputed. Adding just one ambiguous successor to the rotation changes a one-tick proof to no finite bound. Retracting it restores the guarantee. A cached certificate must therefore belong to a particular law version and observation projection.

| Family | Successful pair contributions updated | Rebuilding each time | Retractions leaving support | Finite to unbounded changes |
|---|---:|---:|---:|---:|
| Four states | 1,660,140 | 2,883,584 | 85,310 | 7,842 |
| Three states | 3,116,920 | 8,950,928 | 541,012 | 5,120 |

The counts cover both modes in numeric enumeration order, including final teardown for edits. They omit failed probes, initial compilation and horizon recomputation. Edit order matters. The last column concerns observed recovery and counts adjacent laws in this sweep, not live failure probabilities.

**Boundary.** Typed feature structures express row shape, identity, compatible trajectories and signed event shape across both interpretations. The host still defines the finite universe, membership, indexing, support counts, fixed-point iteration, history and time. The proof needs existential alternatives and multiplicity. A single unified record loses those distinctions. A dense pair graph can take n⁴ support entries and compiling every row pair can itself dominate. Keep the vocabulary shared and specialize the evaluation.

## Decision

Distinguish three contracts when planning refinement. A predictor advances from its summary and commands. A passive observer may additionally consume published evidence. A continuously detailed evaluator maintains the original state. Invalidate proof reuse when the law or projection changes. Account for where the evidence comes from, the cost of widening and the response deadline before choosing a representation. The next practical test is a bulk transpose under changing demand, with producer and transport costs included.
