# Temporal observations and safe advances

[Milestone 4](../../docs/milestones.md#4-temporal-semantics) tests continuous paths under a speed bound in `quad-plan`.
The production [timeline trace](../../docs/cli.md#timeline-traces) also supports `clock NAME`, corrections and sealing.
Its [advance bound](../../docs/observations.md#the-conservative-advance-bound) includes kernel events and horizons.

```sh
make plan-test
build/quad-plan explain proto/plan/examples/clock.quad
build/quad-plan run proto/plan/examples/clock.quad proto/plan/examples/clock.trace --verify
```

## Contract

A `#Timeline` specifies an initial interval and a bound on absolute speed. Each `#Crossing` asks whether a continuous path reaches or exceeds its level. A path can wait or change direction. A hit at either endpoint counts.

1. `predict END [LO HI]` asks about the next segment, optionally conditional on a final interval. The first-hit window uses absolute rational times.
2. `input AT RATE` changes the speed bound from that tick onward. A later announcement at the same tick replaces it.
3. `sample AT LO HI` supplies evidence. It can settle uncertainty. It cannot cross a pending change.
4. `advance TOKEN AT` consumes permission to skip to a later integral tick. A stale token or an unsafe time fails without advancing.

Valid time changes on a sample or an advance. Each accepted request has a new revision. A prediction belongs to one revision. Its replacement or cancellation retracts the entire prior prediction by identity. Inconsistent evidence yields no permission. Unconditional predictions stop at the first scheduled input. The planner refuses a conditional question that spans that input.

The [trajectory summary](../interfaces/TRAJECTORY.md) retains the feasible range and the least endpoint compatible with a past hit. It also records whether every history hit. This preserves the correlation between a past hit and a subsequent reading. The new window describes a hit within the forecast segment, even after a past hit.

## First-hit proof

Use movement units. For speed bound `r` and duration `d`, let `c = r*d`. Let the current range be `[l,h]`, the final range `[a,b]` and the level `T`. Possible starts form

```
[L,H] = [max(l,a-c), min(h,b+c)].
```

An empty interval is inconsistent. If `L >= T`, every feasible path hits immediately. Otherwise a feasible start below the level exists. To hit first at a positive offset, the path must reach the level and still have time to reach the final interval. These conditions give

```
first = max(0,T-H)
last  = c - distance(T,[a,b])
```

An empty window excludes the event. For any positive offset in the window, choose a start below the level within reach. Wait there if necessary. Reach the level at that offset and finish at the nearest allowed endpoint. At offset zero a feasible high start suffices. If both endpoints can stay below the level, a straight segment avoids a hit. Otherwise every path hits the level. At zero speed the feasible path is constant.

The advance bound ignores tentative endpoint evidence. From upper value `h < T`, a duration `k` is safe when `h + r*k < T`. Take the minimum across levels, pending inputs and the requested horizon. A currently high reading or an unresolved past hit blocks advancement. A consumer must resolve the interaction before skipping further. This is a sufficient bound. It makes no claim about future corrections to accepted evidence.

## Evidence

The [walk oracle](tests/time.c) enumerates all integer starts, waits and unit moves for 11,025 questions. It agrees on both window endpoints and all four outcomes. It counts 784 inconsistent, 1,686 excluded, 2,787 possible and 5,768 forced cases. The proof extends the integer check to continuous paths. With `--verify`, a second evaluator propagates the set of unhit endpoints one movement unit at a time.

The [worked trace](examples/clock.trace) starts at zero. A rate change at tick 4 cancels the prediction through tick 20. At speed three, readings of zero at ticks 4 and 12 permit an interior hit of ten between 22/3 and 26/3. The new permission ends at tick 7. A later reading of 14 forces both events. All 72 interrupted forecasts matched fresh runs. Tests reject the old permission and the first unsafe tick.

The direct calculation takes constant work per level and keeps 1,000 bytes on the tested arm64 build. The pending queue takes linear insertion work. The profile accepts 16 levels, 64 pending inputs, times through 1,000,000 and integer speeds through 100. It handles one scalar and one segment per forecast. It does not prove joint event order across independent trajectories or undo external effects.
