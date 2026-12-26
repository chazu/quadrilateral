# What evidence can a reader discard?

A history is a partial assignment to dated observations, including observed inputs. Two histories can have the same length and different value for refinement. We can derive which positions suffice before we know their values.

Run `make history`. The checks also run under `make test`. [The declarations](history.quad) use the existing Quad unifier. [The experiment](history.c) supplies finite domains, unions of cases, time and projection. This is a discrete research fragment.

## One request

Fix a relation R(x,u,y), a sensor O, an answer Q and a window of h transitions. Allow every initial state. A path has fields

    O(x0), u1, O(x1), ..., uh, O(xh).

A mask M names the fields that survive. A record e assigns values to M. An omitted field imposes no equality. A recorded unknown, if the alphabet includes one, is a value. This experiment uses Boolean readings and commands.

Let B(e) be all endpoints of paths matching e. Project B through Q. An empty result means inconsistent evidence. A singleton permits exact publication. More than one answer requires refusal or additional evidence. A singleton need not identify the actual endpoint. Even a known endpoint need not determine a future branch.

At fixed law and time, joining compatible records intersects their path sets. Erasure enlarges the path set. Keep the join on paths until shared constraints have been checked. Intersecting endpoints can be wrong. For a two-state reset to zero, either initial reading permits endpoint zero. Two contradictory reports of that reading permit no path.

**Criterion.** A decoder correct on every realizable record exists exactly when every pair of paths with different final answers differs on a retained field. Necessity follows because the same record cannot decode to different answers. For sufficiency, choose any matching path. All choices give the same answer. This is a hitting set problem. Each disagreeing pair contributes the set of fields that separate it. An empty such set rules out every mask.

[Strong detectability and D-detectability](https://pmc.ncbi.nlm.nih.gov/articles/PMC3117620/) also ask which state pairs an observer can distinguish. [Functional observability](https://arxiv.org/abs/2201.07256) separates a requested function from the full state. Here we price dated fields, allow independent erasure of commands and readings, and require only current answers from a fresh finite window. We make no novelty claim for pair tests.

### Derivation

Start with pairs that disagree on Q. Walk backward from h to zero.

1. If the mask retains this reading, remove pairs with different readings.
2. At zero, accept exactly when no pair remains.
3. Otherwise take all predecessor pairs under R. Require equal commands only where retained. Continue one boundary earlier.

After filtering at t, a pair belongs exactly when it begins two suffixes agreeing on retained fields from t onward but disagreeing on Q. The final test initializes this invariant. Prepending two rows enforces exactly the next command constraint. Filtering enforces the reading constraint. Induction gives the criterion, including dead ends and splits from equal states. No path at all gives vacuous sufficiency and no publishable answer.

Keeping all commands and no readings recovers the forgetting test for full Q. With deterministic total laws, any seed then works. Keeping readings restricts which seeds and branches qualify. Replay from an arbitrary seed can fail. External readings require an independent producer. This analysis cannot promote a passive decoder to an autonomous predictor.

### Checks and counterexamples

The oracle enumerates paths, groups them by retained values and checks each group for conflicting answers. All 349,184 checks agreed across all 256 binary relations, two sensors (constant or identity), depths zero through four and every mask. The test also checks closure under adding evidence. It compares eight typed law and view combinations against the same oracle. Compilation matches candidate rows and view records through unification. The host checks the resulting tables against direct formulas.

| Law on (a,b,c), sensor a | Earliest full answer | Minimum evidence there |
|---|---:|---|
| shift to (b,c,u) | 2 | Last reading and both commands. Commands alone need depth 3 |
| delay to (b,c,b) | 2 | Readings at 1 and 2. The initial a disappears |
| latch to (a,c,u) | 2 | Any reading and both commands |
| mixed to (b,a,u) | 1 | Both readings and the command |
| coupled to (b,a,a AND u) | 1 | Both readings and the command |
| branch to (b,a,arbitrary) | Never | Requesting just (a,b) succeeds at depth 1 |

For mixed and coupled, at every positive depth the exact rule is one reading at each parity of time and the last command. Rotation exposes the two persistent bits. The last step erases c. For the coupled law the old a determines whether the command matters. A uniform plan must allow a true old a. Omitting either parity leaves one bit free. Omitting the last command can change c. All eight endpoints occur for mixed, so any fixed-length full decoder needs at least three bits across records. Three selected values attain that lower bound for one answer.

These are fixed masks independent of values. An adaptive choice can reveal information through its own position. Counting payload alone would then miss part of the evidence. Enumerating all masks costs exponentially many tests. The explicit path oracle is for small cases only.
