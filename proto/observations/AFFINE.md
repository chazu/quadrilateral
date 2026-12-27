# Exact refinement without enumerating the world

The [dated pair test](HISTORY.md) decides whether the evidence determines a request. Explicit pairs are too large for even 60 Boolean fields. For a total affine relation, a basis of possible differences suffices. It gives the exact result for any pattern of missing readings and commands, including correlated nondeterminism.

Run `make affine`. [The pass](affine.c) reads the ordinary Boolean laws in [affine.quad](affine.quad) after elaboration into Quadrilateral's intermediate representation (IR). The tests also run under `make test`.

## Contract and derivation

An affine Boolean expression is an exclusive OR of variables and a constant. Use addition modulo two throughout. The experiment interprets x and y as the state before and after one synchronous step. The scalar command is u. The reading Cx+c and the requested bit Qx+q describe x. A second request asks for the entire state.

Group the IR propagators by source law. Enumerate each small group's truth table, projecting out private inner cells. Refuse shared inner cells. The values at zero and the unit vectors determine a candidate affine equation on the named cells. Accept only if it admits exactly the same rows as the projected law. Thus ordinary AND, OR and NOT can implement an affine expression even though the individual gates need not be affine.

Eliminate the outputs in the simultaneous equations. Reject any remaining restriction on x or u, or a sensor or request that depends on a command or an unresolved choice. The resulting relation is

    y = A x + B u + b + N v.

Each step permits every v independently. Its columns describe the free directions, including any induced changes to other coordinates. For example, y₁ = NOT y₂ gives one shared direction. Treating the two bits as independent admits two impossible pairs.

The pass supports one phenomenon with the declared field convention, up to 60 state bits, 256 cells and ten cells per source law including temporaries. It rejects unsupported shapes, model switching, non-Boolean cells, ports and kernels. A nonlinear conjunction, a guard excluding commands and a command-dependent reading are rejection tests. A refusal only describes this pass. Another set of equivalent equations might pass.

## Exact observer

Represent the candidate set by a point p and a linear space D of differences. Also keep a separate impossible result. Begin with all states. For a known command, advance the point by the affine formula with v=0. Replace D by A D + image(N). For an omitted command use u=0 for the point and add the direction B. Each rule is exactly the image of the old set because each free coordinate ranges over both values.

For a reading o, intersect the candidate set with Cx+c=o. If C vanishes on D, keep the set or report a contradiction according to the point. Otherwise choose a direction that flips C. Shift the point by that direction if needed. Add that direction to every other basis vector that flips C and drop the chosen direction. The resulting basis spans precisely D intersected with the kernel of C. Induction proves equality to the path projection, even with intermittent evidence. Publish a full state only for a nonempty singleton. Publish the target exactly when evidence is consistent and Q vanishes on D.

**Minimum uniform horizon.** Fix the recording policy for all boundaries. It specifies whether the reader receives commands and whether it receives sensor readings. Among realizable records, D depends only on the recording policy. Start with the full space or the kernel of C. One step maps D into that initial space. The update preserves inclusion, so successive spaces descend. Every strict decrease loses at least one dimension. Stop on the first sufficient space or on equal dimensions. In the latter case a remaining disagreement persists at arbitrarily large depth. There are at most n strict decreases for n bits.

A reader with all commands and no readings tests dynamical forgetting. A sensor can remove differences that the dynamics preserve. Unreported choices can add them back. The fixed-policy horizon proof does not authorize a missing packet. The per-record procedure handles omissions explicitly.

## Independent checks

The experiment compared each projected candidate set and both requests against direct finite images. It used 110,715 complete and partial records of depths zero through four across five laws. Four reference relations came from separately unified patterns. A direct predicate supplied the correlated branch. The checks include contradiction, ambiguity and exact answers.

A second comparison used all 256 two-bit affine updates with one input. It varied four choices of a shared noise column, four linear readings, five targets and four evidence policies. Explicit paired trajectories agreed on all 81,920 minimum horizons. Of these, 32,600 were finite. The family tests the symbolic algorithm independently of the source recognizer.

## A tight coupled family

Use two m-bit vectors X and Y. Shift each toward index zero. The new last X is the command. The new last Y is the old Y₀ plus the old X₀. The reader sees Y₀ and requests X₀ or the whole state. Let O(t) be the reading at boundary t, with commands numbered from one.

    X₀(t) = u(t−m+1)                       for t ≥ m
    O(t+m) = O(t) + X₀(t)
    Yⱼ(t) = O(t+j)                          for 0 ≤ j < m

The last equality names the value that the current bit will expose. It requires no future input. For t=2m−1, compute Y₀ from O(t). For j positive, use O(m−1+j) plus u(j). The last m commands give X. Thus 2m−1 commands and the last m readings suffice.

Each of those commands is necessary at that depth. The last m determine X. Each earlier command affects a distinct Y coordinate without affecting any reading through t. Each of the last m readings is also necessary. Changing one initial X bit flips exactly the corresponding reading in that block and a final Y bit. Earlier readings cannot repair either omission. At depth 2m−2 the last initial X bit still has no visible effect but affects the state, so the horizon is tight. Commands alone preserve differences in Y forever. Readings alone miss the newest command. The target X₀ needs m steps even with readings, since at step m−1 it can still depend on an unseen initial bit.

| State bits | Earliest X₀ | Earliest full answer | Required raw fields at that depth |
|---:|---:|---:|---:|
| 2 | 1 | 1 | 2 |
| 4 | 2 | 3 | 5 |
| 8 | 4 | 7 | 11 |
| 16 | 8 | 15 | 23 |
| 32 | 16 | 31 | 47 |
| 60 | 30 | 59 | 89 |

The harness generates and elaborates each law. It removes each required field in turn while supplying all other fields. Each removal leaves one free direction. A separate shift implementation agreed on every eligible full answer across 32 seeds per size. The 60-bit case checked 1,920 such answers. The basis computation avoided a graph with up to 2¹²⁰ ordered pairs. It still stores up to n directions of n bits each. A full-state simulator with a known seed uses just n state bits. Raw evidence count, observer memory and simulation cost are different measures.

**Decision.** Derive exact guarantees from equations when the IR can certify the relation. Project to the requested quantity before requiring a full reconstruction. For unsupported laws use another proved method or retain detail. The pass makes no approximation claim for continuous quantities.
