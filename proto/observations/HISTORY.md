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

## Every boundary after warmup

Suppose a new reader can arrive at any tick. It receives only fields bought within the last h steps, including the initial reading. There is no saved posterior or older checkpoint. Choose the schedule independently of values. Each recorded command or reading costs one unit once, even when windows overlap. This measures acquisition or logging rate. It excludes indexing, storage duration and decoding. If a reader can carry state indefinitely, it can sometimes stop buying readings altogether.

**Minimum rate theorem.** For any finite alphabet of acquisition choices, a fixed positive window and additive per-tick prices, a periodic schedule attains the minimum long-run average whenever a schedule exists. This holds even against nonperiodic fixed schedules.

Make an edge for each sufficient mask. Its source drops the newest command and reading. Its destination drops the oldest reading and following command. The remaining 2h−1 positions overlap exactly. Price the edge by its newest two choices. Thus walks are precisely feasible schedules, up to a bounded startup cost. With no initial restrictions, any cycle can start immediately by buying its initial overlap. In a finite walk, remove cycles until fewer edges remain than vertices. The removed cycles each cost at least the minimum cycle mean times their length. The remainder has bounded cost. Dividing by length proves the lower bound even for the lower limit. Repeating a cheapest cycle attains it.

[The solver](schedule.c) starts with the all-fields loop. If this loop is illegal, upward closure rules out every mask. For a candidate cycle of cost C and length L, give each edge of price w the integer weight Lw−C. A negative cycle improves the ratio. Relax shortest distances from all vertices, initially zero. An improvement on round V for V vertices yields a negative predecessor cycle. Otherwise the distances certify

    d(destination) − d(source) ≤ Lw − C.

Sum around any cycle to check the lower bound. Each improvement strictly lowers the ratio among finitely many simple cycles. The harness verifies every inequality and the cost and overlap of the returned cycle. For one lost reading per window, it admits a mask only if removing any one reading still succeeds. Loss locations are known. Commands remain reliable.

### Results

Each entry measures fields per tick. The experiment checks depths 1 through 4 against the formulas below. A dot buys nothing, U a command, O a reading and B both.

| Law and request | h=1 | h=2 | h=3 | h=4 |
|---|---:|---:|---:|---:|
| Mixed, full | 2 | 2 | 3/2 | 3/2 |
| Coupled, full, one loss | impossible | impossible | 2 | 2 |
| Branch, just a and b | 1 | 1 | 1/2 | 1/2 |
| Latch, full | impossible | 4/3 | 5/4 | 6/5 |
| Latch, full, one loss | impossible | 5/3 | 3/2 | 7/5 |
| Shift, full | impossible | 2 | 1 | 1 |
| Delay, full | impossible | 1 | 1 | 1/2 |

**A cheapest window need not tile.** At depth two, mixed needs one command and two readings for one request. Repeating two readings per three ticks eventually gives the pattern 101. Its two readings have equal parity. Every missing reading would be the center of such a deficient window, even if both neighbors were present. Every tick also needs its own command. The optimum is B every tick. Depth three permits BBUU. Depth four saves nothing further.

For arbitrary depth let k = floor((h+1)/2). Each parity must supply a reading in every consecutive k positions of that parity. Such a block occurs as the smaller parity class of some window. Conversely each window contains at least k positions per parity. To tolerate r known reading losses per window, each block needs r+1 readings. This requires k ≥ r+1. Buying r+1 positions per period k on each parity attains the counting bound. Mixed and coupled therefore cost exactly 1+(r+1)/k. Branch with the narrower request saves the entire command term. Delay uses only readings from time 1 onward within each window, so replace k by floor(h/2) and omit commands.

Latch needs the newest two commands and any r+1 readings per h+1 positions. Periodic sampling attains 1+(r+1)/(h+1) when feasible. Shift needs every current command. Depth two also needs every current reading. At greater depths the last three commands suffice. In particular two laws with the same minimum of three fields for one answer can have different optimal acquisition rates.

Both search spaces grow exponentially with h. The graph here has at most 128 vertices. These results justify schedule comparisons for bounded windows. They give no production scheduler or CPU speedup.

## Correcting the evidence at a fixed endpoint

[The correction experiment](revisions.c) uses the same declared laws. Each dated `#Entry` constrains a command and the reading after it. Either can be absent. Unification compiles nine partial patterns against four ground records. The reader stores one pattern number per tick. It checks revision order and the old pattern before replacing one entry. A correction changes knowledge at evaluation time. It advances no simulated clock and commits no state to the world.

For entry i, keep the relation Tᵢ of all transitions compatible with that entry. A fragment denotes the ordered relational product of its entries. Use the identity relation for an empty fragment. Composition is associative because both bracketings existentially quantify the same intermediate states. Apply the product to the initial candidate set filtered by the initial reading. Project the result through Q only at the end.

**What must a reusable fragment remember?** Two fragments are interchangeable for every incoming set and full endpoint set query exactly when their relations agree. Equality suffices by composition. If a row differs, the singleton containing that source distinguishes them. A cache of the endpoint set from one prior can therefore be insufficient. Under toggle, (a,b,c) becomes (b,a XOR u,u). Command sequences 00 and 10 with no sensor readings both permit every endpoint with c=0 from an unrestricted start. From 000 they give 000 and 100 respectively. The executable test checks both contexts. Restricted priors or weaker queries can permit more compression.

The reader distinguishes inconsistency from ambiguity. Both retract any old exact answer. A new singleton inserts its answer unless it equals the previous one. Consolidate after the whole replacement. A rejected revision leaves the reader unchanged. Impossible evidence remains available for correction. The host must supply a fixed law, projection, initial candidate set and dated window throughout.

### Implementations and proof obligations

1. Replay applies each entry to the candidate set. A precomputed table covers all 256 input sets for each entry.
2. Prefix stores the set after every step. After an edit it stops at the first unchanged set. The remaining suffix applies identical functions to equal arguments.
3. Tree stores a balanced product of relations. Recompute the ancestors of the edited leaf until the product stops changing. Recomputing each affected join preserves alternate supports. This takes at most log₂(n) products for n entries, each potentially cubic in the state count.
4. Affine specializes command flips after a fixed initial segment. For three Boolean coordinates, recover the constant and response columns from zero and unit inputs. Check the formula on every row, rejecting branching or nonlinear tables. In arithmetic modulo two the update is Ax + Bu + c. A command flip at tick i changes the endpoint by A^(n−i)B. The constant cancels and each later step multiplies the difference by A. Precompute these vectors backward once. A flip then needs one lookup and XOR.

The last proof assumes a unique endpoint, fixed earlier evidence, known later commands and no later readings that can exclude paths. Each original path maps to a corrected path from the same seed and vice versa. The implementation refuses edits outside that contract. For shift, the response vanishes after three steps. For toggle it persists. This gives an independent way to derive when a correction expires.

### Checks and timings

For shift, toggle, coupled and both branch queries, the oracle visits every path compatible with each four-entry log. Replay, prefix and tree matched its projected sets and signed publications on all 5 × 9⁴ × 4 × 8 replacements and their reversals. There were 389,376 inconsistent, 281,664 exact and 378,720 ambiguous results before reversal. Tests also reject stale old values and repeated revisions. The affine checker rejects coupled and branch.

Run `make history-bench`. The timed workload fixes the initial and first readings and the first command to zero. Every subsequent entry records only a command. A repeatable sequence flips one later command per revision. Each method checks the old fact, updates the log and computes the signed answer. An untimed pass compares every edit across all four methods. Timed runs check matching digests.

Median nanoseconds per correction on Darwin arm64, Apple Clang 21 at `-O2`. Each of three runs rotates method order across seven trials. Each trial warms 128 edits and times 4,096. Entries are medians of the three trial medians.

| Law | Entries | Changed answers | Replay | Prefix | Tree | Affine |
|---|---:|---:|---:|---:|---:|---:|
| Shift | 16 | 827 | 10.99 | 5.62 | 62.99 | 6.10 |
| Toggle | 16 | 4,096 | 10.99 | 11.47 | 72.75 | 7.57 |
| Shift | 256 | 43 | 252.69 | 5.13 | 68.85 | 5.37 |
| Toggle | 256 | 4,096 | 256.84 | 133.06 | 164.55 | 7.57 |
| Shift | 4,096 | 3 | 4,511.23 | 5.62 | 73.24 | 7.57 |
| Toggle | 4,096 | 4,096 | 4,414.31 | 2,193.36 | 246.34 | 7.81 |

Replay retains n payload bytes. Prefix and affine each use 2n including the log. Tree uses 17n including its unused root slot at index zero. At 4,096 entries this gives 4,096, 8,192 and 69,632 bytes respectively. These sizes exclude reader fields, allocator overhead, edit inputs and shared tables (2,632 bytes). Building each index takes linear work in n at fixed state size. Times exclude construction, compilation, evidence production, transport and consumer delivery. These are repeated local corrections to a long-lived log. Small differences at nanosecond scale need caution.

The tree lost to replay for short logs. It beat prefix for long persistent changes and lost badly when changes expired quickly. The derived affine update had the lowest median for long persistent changes. A specialized shift reader could retain only three commands if it gave up validation of older edits. The comparison gives no reason to install a general tree in the runtime.

## How much history must survive arbitrary corrections?

A reader can forget a command for its current answer and still need it after a later correction. The correction protocol determines the lower bound.

Fix a finite window of n entries. Each position i has a finite alphabet Eᵢ. Let F map the whole record to the required output. Include inconsistency and ambiguity as separate outputs alongside exact answers. Allow any initial record, including inconsistent records. An update specifies a position and a replacement symbol. It supplies no old value. The reader must answer now and after every sequence of such writes without consulting external storage. We call these blind writes.

**Exact state count.** At each position i, group two symbols together if substituting either gives the same F for every assignment of the other positions. Write cᵢ for the number of groups. The smallest deterministic reader has exactly

    product over i of cᵢ

states. Its minimum fixed storage is the ceiling of the base-two logarithm of that product in bits, excluding fixed code and tables.

*Upper bound.* Keep the group at each position. Define the output using any representatives. Changing one representative at a time preserves F by definition. A write replaces one group. This construction says nothing about the time or table size needed to read F.

*Lower bound.* Two different group vectors disagree at some i. By definition some context of the other positions distinguishes those two symbols. Apply the same writes to both records to install that context everywhere except i. The answers must then differ. A deterministic reader cannot have started in the same state. All vectors are possible, so the product is necessary.

The argument also works for restricted initial sets if every vector can be installed by writes. It can fail with restrictions on the writes themselves. For example, a trusted flip of a known Boolean command supplies its difference. A toggle reader can update a retained endpoint using just that difference and the precomputed response. If the reader must also reject incorrect old values at any position, any unequal records are distinguishable by a validation request. The full log used in the benchmark pays for that stronger contract.

### A finite forgetting horizon with unbounded storage growth

Consider shift over n ≥ 3 steps. With a known seed and only known commands, the last three commands suffice. All eight triples produce different endpoints. Earlier writes have no effect. For toggle, every command can affect the endpoint. Set all other commands to zero. A difference enters b and rotates forever. Thus blind writes require 2ⁿ states for toggle even though there are only eight fine states.

Now allow unrestricted initial state and partial evidence on shift. Each slot contains a command and its following reading. Each field can be zero, one or absent. The first two readings constrain independent initial bits that never affect later answers. From step three on, each reading must equal the command two steps earlier whenever both are present.

The minimum is exactly **3^(2n−2) states**. Drop the first two readings to get the upper bound. For necessity, every later reading can conflict with its corresponding command. Choose that command to distinguish two different reading symbols and leave all other slots empty. This works even when the two symbols at the tested slot also differ in command. Likewise, test any command through step n−2 with a later reading. For either final command, fix the other two endpoint bits consistently and distinguish its two values or absence by the resulting answer. Thus the first two slots have three classes each and the rest have nine. The product theorem applies.

[The storage check](storage.c) computes the groups by substitution. An independent algorithm starts by partitioning complete records by current output. It splits each class by the successor classes under every blind write until stable. Each split witnesses a distinguishing write sequence. At stability all future outputs agree by induction. The two state counts matched for all four-slot cases.

| Law and request | Classes per slot with partial evidence | Minimum states | Minimum bits |
|---|---|---:|---:|
| Shift | 3 × 3 × 9 × 9 | 729 | 10 |
| Toggle | 3 × 9 × 9 × 9 | 2,187 | 12 |
| Coupled | 3 × 3 × 3 × 9 | 243 | 8 |
| Branch, full | 3 × 3 × 3 × 3 | 81 | 7 |
| Branch, two bits | 3 × 3 × 3 × 3 | 81 | 7 |

The two command-only controls gave 8 and 16 states for shift and toggle. The partial cases each explore 6,561 records. Full branch recovery is impossible even with all readings. The reader still needs state to distinguish contradictory evidence from ambiguity.

## Follow-up on the remaining questions

[The restart experiment](RESTART.md) answers the finite question below for a sealed prefix and blind corrections. [Model switching](SWITCHING.md) and [trajectory observations](../interfaces/TRAJECTORY.md) extend the fixed-law result under additional assumptions.

A restartable reader can use a fixed window. A continuous reader can sometimes retain the rotating bits after observing them once. Arbitrary corrections can defeat both savings. The next question is how to price a bounded correction interval together with a restart deadline. Which evidence may expire when the reader must also validate a corrected prefix? The product proof assumes that every other slot can change. A sealed prefix needs a separate summary. Variable laws, hidden events between readings and continuous time remain outside these proofs.
