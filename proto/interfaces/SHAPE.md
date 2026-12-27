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
