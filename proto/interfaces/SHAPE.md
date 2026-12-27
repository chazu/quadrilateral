# Can the compiler remove unification from a join's inner loop?

Yes for a structural fragment. [The recognizer](shape.c) operates on the resolved [typed rules](rules.quad). It does not dispatch by the rule's name. The arc fields are now text variables. A query supplies a finite set of names. The original ground oracle still uses a, b and c.

## Recognition and proof

Check the support and timing contract first. The specialization requires an immediate counted query. Inspect the resolved nodes for the two inputs and result. Reject additional record expressions, constants, restricted leaf types, repeated fields within an arc and free results. Require one node shared between inputs. Require the two result fields to be the two remaining input nodes in either order.

On ground text the only remaining constraint is equality of the shared coordinate. Choose the input providing the result source as the left matrix. Transpose each matrix if needed to put the shared coordinate in the middle. For each result (i,j), multiply the two counts for each middle label k and sum over k. Every compatible pair contributes exactly once, and every term is compatible. This proves the specialization for the stated shape on any finite label dictionary. The program here joins a relation with itself. This is ordinary integer matrix multiplication, including transposed operands.

Constants and free outputs still have a finite table interpretation. An unsupported timing or support contract needs its own evaluator. Refusing this specialization cannot change either contract.

## Comparison

Run `make shape` or `make shape-bench`. The test checks 512 supports with deterministic weights one or two on the present arcs for four different path-sharing patterns. All 2,048 queries agree in every result count.

- Direct unification starts with prepared ground input pairs. Each active pair needs one unification. The evaluator reads the two projected fields directly and allocates one temporary store per query.
- The table compiles the 729 ground compatibility tests once and reuses their masks.
- The structural method resolves the shared paths once and runs the resulting matrix product on three labels.

Median of three runs on Darwin arm64, Apple Clang 21 at `-O2`. Each run takes the median of seven trials with rotating evaluation order. All methods contribute the same weighted result checksum. For timer resolution the evaluator repeats a 512-query sweep once, 32 or 256 times respectively, rotating its starting position. Path recognition averages 128 calls per timing sample.

| Program | Table setup µs | Path setup µs | Unification ns/query | Table ns/query | Matrix ns/query |
|---|---:|---:|---:|---:|---:|
| paths | 214 | 2.50 | 7,441 | 51.3 | 6.9 |
| peers | 212 | 2.50 | 8,176 | 49.8 | 6.8 |
| fork | 230 | 2.45 | 7,609 | 54.4 | 6.8 |
| back | 209 | 2.44 | 7,986 | 49.9 | 6.9 |

Setup excludes generating and loading the common source and ground fixtures. Those costs favor the structural approach in a fresh process because it does not need the fixtures. The experiment does not quantify that difference. Query timing excludes world reads, delivery and plan construction. Each matrix has just nine entries. Compiler unrolling and allocation affect the comparison. This shows a specialization opportunity, with no universal crossover or end-to-end speed claim.

## When is a signed update cheaper?

[The larger experiment](indexed.c) starts with the same typed path recognizer. It loads no ground triple table. The host assigns dense integers to a finite dictionary of labels. Counts are zero, one or two. A requested product entry has at most 64 middle labels and count at most 256. Run `make indexed` or `make indexed-bench`.

Four methods consume the same ordered changes and return the same requested counts.

1. **Point** maintains the input matrix and bit indexes for rows and columns. For each requested tuple, intersect the relevant indexes and multiply counts only at common labels.
2. **Dense** clears and recomputes the product, skipping zero left coefficients and scanning contiguous rows for the path workload. It needs no input index.
3. **Sparse** clears and recomputes the product, visiting the Cartesian product of incident supports at each middle label.
4. **Delta** keeps the product. For each edit it changes the left operand against the old right, changes the input and indexes, then changes the right against the new left. Only the final revision is visible.

For one edit d the delta method evaluates J(d,A) + J(A+d,d). Expanding restores the cross term, including an arc joining itself. Summing the successive changes telescopes to the difference for the whole batch. For a path join, work per edit visits the old successors of the target and the new predecessors of the source. Dense recomputation scans n columns per active left entry after finding them. Sparse recomputation visits the sum of incoming times outgoing degrees. Both also clear the output.

All four methods agree on every output after every batch in a separate verification pass. It covers four orientations at 8 and 32 labels and the following path workloads at 16 and 64. Each batch replaces equally many present and absent entries without replacement. Large batches replace the entire support. Timed methods include edits, index maintenance, calculation and a matching checksum of the requested results. A single request moves by stride 137. All requests means every ordered pair. Timings exclude setup, initial materialization, generation, verification and external delivery.

Median microseconds per batch on Darwin arm64, Apple Clang 21 at `-O2`. Each of three runs rotates order over seven trials per method. Each trial warms 32 batches and times 512. Entries are medians of the three medians.

| Labels | Present | Edits | Reads | Point | Dense | Sparse | Delta |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 16 | 128 | 2 | 256 | 2.082 | 0.486 | 0.791 | 0.131 |
| 16 | 128 | 256 | 256 | 1.498 | 0.635 | 1.014 | 6.559 |
| 64 | 256 | 2 | 1 | 0.008 | 2.506 | 0.832 | 0.020 |
| 64 | 256 | 2 | 4,096 | 4.355 | 3.676 | 2.016 | 1.162 |
| 64 | 256 | 512 | 4,096 | 11.578 | 6.221 | 3.031 | 12.092 |
| 64 | 2,048 | 2 | 1 | 0.027 | 10.287 | 39.986 | 0.123 |
| 64 | 2,048 | 2 | 4,096 | 75.045 | 11.629 | 41.494 | 1.277 |
| 64 | 2,048 | 4,096 | 1 | 4.018 | 12.705 | 44.008 | 250.035 |
| 64 | 2,048 | 4,096 | 4,096 | 78.260 | 14.037 | 45.551 | 252.127 |

At 64 labels each input uses 4,096 bytes. The two indexes add 1,024 bytes. An output matrix adds 8,192 bytes. This gives 5,120 bytes for point, 12,288 for dense and 13,312 for sparse or delta, excluding control records and the shared edit log. One 64-bit support word per row limits this evaluator to 64 labels. Small timing differences can be noisy.

**Decision.** Compile the compatibility relation once. Choose a physical evaluator using demand, expected edits, degrees and storage. In this sweep point won for one read. For full demand, delta won on small edits. Rebuilding won on large edits, sparse for low density and dense for high density. These results give counterexamples to any fixed choice among the four. They do not establish a portable threshold or justify a new scheduler.
