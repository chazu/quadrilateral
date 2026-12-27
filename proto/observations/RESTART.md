# How much history must survive a restart?

A short recovery horizon does not justify deleting the same amount of evidence from every reader. The reader's obligation to detect contradictions can outlive the dynamics.

Run `make restart`. [The experiment](restart.c) uses the [typed laws and evidence alphabet](history.quad) from the [history experiments](HISTORY.md). It also runs under `make test`.

## Contract

A finite observer has a state p, a deterministic transition for each evidence symbol and an output F(p). Each state is reachable from its initial state. In this experiment p is a set of possible endpoints. Its transition takes the relational image under an entry. Its output distinguishes inconsistent evidence, an ambiguous answer and each exact answer. The empty set stays empty. The observer can process a branching law.

A restart occurs after at least k entries. The sealed prefix determines p. The last k entries form an editable word w. A blind write replaces any one of those slots without supplying its previous value. An append seals the oldest editable entry and introduces a new one. With k=0 the observer seals every append immediately. The reader must answer after d new appends and after every operation thereafter. Writes consume no deadline time. Before the deadline the reader may stay silent.

What is the minimum number of different snapshots the reader must distinguish? Assume deterministic decoding, arbitrary future symbols and edits, a fixed law and query, and no side information such as the prefix length. Count information at restart. Working memory after restart and fixed code can be larger. A snapshot for d=0 also gives the minimum streaming state after warmup. Validation of old values, replay from an outside log and loss of an unreported final packet are different contracts.

[Sliding window language recognition](https://arxiv.org/abs/2402.13385) studies the current suffix. Here the sealed past still constrains the answer, and the reader must handle edits inside a moving suffix.

## Exact count

Write p·v for the state after reading v. Let p ~ⱼ q mean that F(p·v) = F(q·v) for every word of length at least j. At j=0 use ordinary deterministic machine minimization. At j+1 compare successors under each symbol using ~ⱼ. Splitting a nonempty word at its first symbol proves the recurrence. The partitions coarsen, so they stabilize on a finite machine.

1. Group sealed states by ~ₖ₊d. Let P range over these classes and choose any representative p.
2. For each slot i, starting at zero, group letters a,b when p·ua ~ₖ₋₁₋ᵢ₊d p·ub for every word u of length i. Write c(P,i) for the number of groups.
3. The minimum snapshot count is the sum over P of the products over i of c(P,i). An empty product is one. Round the base-two logarithm of the sum up to get fixed-width bits.

**Sufficiency.** At any requested output, the original prefix is followed by k slots, possibly overwritten, and at least d appended symbols, also possibly overwritten. Prefixes in P give the same output for all such words. Within any slot, two grouped letters have the same effect in every left and right context of these lengths. Replace letters one at a time. A slot already overwritten presents the same new letter in both executions. Decoding any representative snapshot thus suffices throughout the future. This also shows why the letter groups do not depend on the chosen representative.

**Necessity.** For different prefix classes, take a distinguishing continuation of length at least k+d. Write its first k symbols into the slots and append the rest. Within a prefix class, if the letter groups differ at slot i, install a distinguishing context on all other slots. Append the rest of that context, at least d symbols. These actions distinguish the snapshots. All combinations occur because the suffix can be written freely. This proves both the product within each class and the sum across classes.

**Cost of derivation.** For each prefix representative, advance the set of states reachable by all words of length i. Check letter pairs on that set using the precomputed classes for the remaining length. This avoids enumerating editable words. With a fixed observer, the number of comparisons grows at most linearly in k after stabilization. Counts can require large integers. The observer itself can need exponentially many sets of fine states.

## Bounded or linear memory

For a fixed finite observer and delay, the minimum snapshot size in bits is either bounded or grows linearly in k. This statement depends on unrestricted blind writes.

Let E be the stable partition of ~ⱼ. Let L contain states reachable after arbitrarily many steps, starting from any reachable state. The image of all states under all symbols is a subset of the starting set. Iterate that image until stable to find L. Equivalently, a state belongs to L exactly when some cycle can reach it.

If some state of L has two successors in different E classes, choose a prefix on a cycle that reaches that state. Looping before exit makes this state reachable at slot positions in an arithmetic progression. Those two letters stay distinct at each such slot because every ~ⱼ refines E. The product therefore needs at least one bit per occurrence, a linear lower bound. The raw suffix plus a finite prefix identifier gives the upper bound.

Otherwise every slot sufficiently far from the start sees only states of L. Every slot sufficiently far from the end uses E. All interior slots then have one group. Only a bounded number of end slots and the finite prefix identifier matter. This proves the dichotomy and gives a decision procedure.

## Evidence

The oracle builds the full machine of (p,w) pairs. At delay zero it partitions by current output and repeatedly splits by every append and write. At positive delay it compares append targets using the preceding delay's classes. It closes under writes at the current delay until stable. A sequence of writes followed by one append characterizes the first step toward the deadline. The test compares the entire partition with the derived encoding, including which histories merge.

The checks covered 1,086,755 raw states summed over deadlines and cases. They used d from 0 through 4 and k from 0 through 3 on six typed cases. They also used k through 2 on all 256 binary relations with two sensors. Of the 512 binary cases, 497 met the linear-growth criterion for partial evidence. These include partial and empty laws. This is a classification of a finite family.

| Law and known evidence | k | Prefix classes at d=0 | Snapshots at d=0 | At d=1 | At d=3 | Bits as k grows |
|---|---:|---:|---:|---:|---:|---|
| Shift, commands | 3 | 1 | 8 | 4 | 1 | bounded |
| Toggle, commands | 3 | 4 | 32 | 32 | 32 | linear |
| Shift, partial | 2 | 10 | 166 | 122 | 122 | linear |
| Shift, partial | 3 | 10 | 1,090 | 1,090 | 1,090 | linear |
| Toggle, partial | 3 | 10 | 3,322 | 3,322 | 3,322 | linear |
| Branch, partial, full or two-bit query | 3 | 10 | 120 | 120 | 120 | linear |

Command cases start at known zero. Partial cases start from all eight states. Each entry permits an omitted command, an omitted reading, both or neither. The reading follows its command.

For shift with known commands, only the last max(3−d,0) old commands can affect the answer. Every arrangement of those bits can occur. For toggle, every old command flip still changes one rotating bit arbitrarily far into the future. With k positive the prefix must distinguish four rotating pairs and the suffix needs k bits. Waiting does not help.

For shift with partial evidence, the first new reading can contradict a command from two steps before it. Once the reader detects that contradiction, later forgetting cannot repair it. Even a physically valid sealed prefix can disagree with future evidence. For example, take prefixes ending with different penultimate commands. Append a reading agreeing with only one, then append arbitrary commands without readings. One path stays feasible and the other stays impossible. This defeats an arbitrary wait. A producer guarantee excluding contradictory evidence changes the question.

**Project decision.** Derive the restart summary from the output, allowed corrections and deadline together. A consumer that audits corrections cannot inherit a command-only replay guarantee. The bound counts snapshot information. It does not bound wall-clock latency or require the runtime to materialize the minimizing machine.
