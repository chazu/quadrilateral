# Which guarantees survive a model change?

Proving recovery for each active model does not prove recovery for a schedule of those models. Run `make switching` for [the experiment](switching.c).

## A switch can preserve detail forever

Use two bits (high, low). Model A sends them to (0, high). Model B sends them to (low, 0). Each forgets the initial state in two steps. Alternating A then B preserves the original high bit forever. Recording the mode sequence alone cannot recover it. With high-bit readings at both boundaries and a known mode, one step suffices. Under A the old reading gives the new low bit. Under B the new low bit is zero.

There is also a timing remedy. Suppose the full state in every deterministic total mode is recoverable within h uninterrupted steps. Suppose every run of a mode lasts at least h steps. The reader knows the modes and every intervening deterministic change of representation. Then 2h−1 steps suffice for any window starting at any offset. Either the first h steps agree in mode, or the window contains h steps in the next mode. Propagate the exact state from that point forward. A clipped window of two steps can still contain AB when h=2. All six allowed three-step windows in the example recover. An unobserved choice in a later map can break this proof.

In Quadrilateral, a map can run without advancing physical time. Count actual transitions of each law. A switch is a separate relation, even if the example uses identity maps between regimes. Neither elapsed seconds nor a model name at the end determines the sequence of laws.

## Uniform test for arbitrary schedules

Form two paths. Constrain their modes to agree if recorded. Otherwise choose them independently. Match observed values and ask whether their final states can differ. The [recovery proof](RECOVERY.md) applies to this enlarged relation. There are 16 ordered pairs for four states. A pair path of 16 edges ending in disagreement contains a cycle. Repetition and suffixes then give arbitrarily long ambiguous histories and no finite bound.

The experiment checks every ordered pair of deterministic maps on four states. It compares backward search from unequal endpoints with forward candidate sets grouped by actual logs. The known-mode counts also reproduce the original two-command experiment.

| Readings | Each alone recovers | Any known sequence | Any hidden sequence | Known, finite but slower than both |
|---|---:|---:|---:|---:|
| None | 4,096 | 1,840 | 568 | 480 |
| High bit | 36,864 | 35,712 | 9,512 | 0 |

Each row has 65,536 pairs. The joint property quantifies over **all** schedules. For a specific recorded sequence, a direct image can succeed earlier. To restrict schedules, include the schedule automaton's state in the paired relation and specify the allowed starting phases. Do not extrapolate the unrestricted counts to a workload.

## Combining symbolic proofs can lose precision

The [affine pass](AFFINE.md) compiles 64 generated linear laws of two private bits into three coordinates. The update ignores the previous public bit. The high output bit is public. A fixed sequence preserves a linear space of differences. Across different recorded sequences, the exact result is their union. Applying each mode to the union, keeping differences with zero public bit and taking the union again is exact. Each surviving difference has a predecessor and a mode. Conversely every pair of indistinguishable paths follows one such sequence.

Storing only the linear span of that union saves a representation choice. It may invent differences. It gives a sufficient certificate when the span reaches zero, since image and filtering preserve inclusion. In the absence of observation filtering, linear image distributes over span and this particular loss disappears for a full-state zero test.

Represent private differences as integers 0 to 3. Law A maps them to [0,0,1,1], and B to [0,4,3,7]. Outputs 4 and 7 have a visible difference. From all four possibilities the exact sets after filtering are {0,1,3}, {0,1}, {0}. The span of the first set reintroduces 2 as 1 XOR 3. It then repeats forever.

All 4,096 ordered pairs agreed with independent execution from every state under every mode word through depth three. At most three nonzero differences can disappear, so this decides the uniform horizon. Of 1,450 recoverable pairs the single span missed 336. It certified no wrong or late finite bound in this family.

**Decision.** Include map semantics, version and recorded model changes in the proof. Require a joint guarantee for automatic expiry across arbitrary switches. Otherwise check the actual window or preserve the evidence. Treat failure of a sufficient test as an unknown result.
