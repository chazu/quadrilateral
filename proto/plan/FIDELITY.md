# Exact changes of representation

[Milestone 5](../../docs/milestones.md#5-automatic-fidelity-management) gives a single finite law several physical representations. The automatic policy changes the active representation at a revision boundary. A change takes no simulation time.

This study measures packed projections in `quad-plan`.
For [physical model maps](../../docs/observations.md#real-model-changes), run `quad` with `--policy fidelity` for explicit switches or `--policy auto` for selection by demand.
The [production comparison](../../docs/reports/production-performance.md#latency-and-memory) accounts for recovery bursts.

```sh
make plan-test
p=proto/plan/examples/fidelity
build/quad-plan explain "$p.quad"
build/quad-plan run "$p.quad" "$p.trace" --verify --decisions
build/quad-plan bench "$p.quad" "$p.trace"
```

## Author contract

Each `#Representation` names the registers to keep. Use spaces between names, `*` for all registers and `-` for none. Declare exactly one complete representation. A positive `cost` ranks alternatives. It estimates the relative cost per step. The selector prefers smaller costs, then narrower vectors, then names in lexical order.

An optional `#Invariant` names a field that must stay constant on **every** transition. An incorrect declaration fails compilation. Each eligible representation must retain that field even when nobody reads it.

The planner derives the remaining conditions from the relation. Each projection P partitions detailed states into sets with equal codes. Such a set is a fiber. For every command u, the next code P(F(x,u)) must agree throughout each fiber. Otherwise some hidden state can affect a later transition. A readable field must also agree throughout each fiber. These tests give the exact coarse transition and every legal joint read.

The [example](examples/fidelity.quad) offers six representations. The compiler rejects three. One depends on a hidden register. Another drops the conserved tag. The third loses a persistent phase. The remaining three store two, three or five bits per lane. The selector chooses one representation for the population from the visible fields. When no lane is visible, only the invariant and the recovery obligations remain.

## Exact reconstruction

Retain the current code and the last h raw commands. An input that has no effect on a public observation can still affect a detailed register. The log therefore precedes the planner's ordinary command minimization.

Start with all ordered pairs of detailed states. At each iteration take the image under all commands, applying the same command to both states. After h steps the pairs describe exactly the endpoints possible under identical h-command suffixes. The induction follows by appending one command to a common suffix.

Recovery at depth h is possible exactly when no distinct endpoints share a current code. A surviving pair supplies two histories with the same evidence and different detailed states. Conversely the actual endpoint is in the suffix image. Intersect that image with the current fiber. If no such pair survives, the intersection is a singleton. This also proves minimality for an arbitrary start. A known initial state can permit a shorter window.

The pair sets descend from the full relation. A fixed point with a surviving ambiguity refutes any finite depth under this contract. The planner checks all command sequences together. In [the switching example](examples/regimes.quad), either constant mode forgets both registers after two commands. Alternating them preserves a bit indefinitely. The compiler refuses the empty representation. A change of storage cannot supply a missing guarantee about changes of law.

Before the first full window, replay begins at the declared singleton seed. A projection to a subset of the current registers needs no replay. All other changes reconstruct and encode the detailed state. No old detailed vector remains afterward. The log retains the maximum certified depth across eligible representations. The shared suffix and the exact coarse transitions prove correctness by induction over arbitrary storage changes.

## Checks and costs

The [independent test](tests/fidelity.c) propagates families of endpoint sets indexed by common input words. Across 65,536 two-bit updates and four projections, 122,880 projections failed the transition test. Of the rest, 68,720 admitted a finite horizon and 70,544 retained ambiguity. Both algorithms agreed throughout.

A second test changed demand across 2,304 revisions with 1 to 129 lanes. It exercised 1,152 switches, including 720 promotions. The verifier checked the recoverable **detailed** state of every lane, the joint views and their signed changes. A two-frame budget disabled both three-frame representations.

The first implementation evaluated the suffix image separately for every lane. On the [15-revision trace](examples/fidelity.trace) the coarse payload started at 305 bytes. The ordinary continuous method retained 1,024 bytes. The largest simultaneous allocation during a switch reached 1,082 bytes. This includes both packed vectors, a pad byte per vector, log headers and exceptions. It excludes the immutable tables, view, delivery buffers and verifier.

The original promotion evaluated 32, 16 and 8 candidates per lane, then encoded the result. At 1,024 lanes that took 58,368 operations. The trace took 186,368 transitions and map operations against 6,144 continuous transitions. These counts omit indexing and packing costs. Compact storage alone cannot justify an automatic switch.

## Limits

This certificate covers known seeds and total deterministic Boolean laws without external readings. The joint observer handles unsupported evidence profiles. The invariant test concerns Boolean fields. The result does not establish numerical stock conservation, a bound on approximation error, or safe changes between unrelated kernels. The planner does not replace the runtime's [map kernel](../../docs/adr/0010-models-and-switching.md).

## Sharing recovery work

During a single switch, the start set and replay depth stay fixed. Equal command suffixes have equal images. The evaluator reuses the previous lane's image when the raw suffixes match. It applies the current lane's fiber separately. This needs one image and a 256-byte key on the stack. The verifier still reconstructs every lane independently.

Run `sh proto/plan/fidelity-bench.sh` to compare two edit patterns. The baseline used the same script with the executable from `ac24440`. Each trace has 288 revisions and 1,024 lanes. Times give median microseconds per revision across seven trials on arm64 with Clang at `-O2`.

| Exceptions per step | Original | Shared | Continuous | Peak map operations before and after | Peak shared payload |
|---|---:|---:|---:|---:|---:|
| One | 8.024 | 3.608 | 0.674 | 58,368 to 1,192 | 1,098 B |
| Every other lane | 8.976 | 9.153 | 1.274 | 58,368 to 58,368 | 1,458 B |

Per-step variation limits the precision of the small timing differences. Sharing removes repeated work on contiguous runs. Alternation defeats it. A compact steady state can justify the choice under a storage constraint. These results give no general speed advantage over a byte per lane. Keep representation selection opt-in through the source declarations.
