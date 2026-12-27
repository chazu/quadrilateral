# What does agreement with a kernel mean?

A complete stream of a world's settled values and equivalence to the declared laws are different guarantees. The first describes what the evaluator did. The second asks whether another evaluator can replace it for specified consumers.

Run `make operations`. [The source](operations.quad) declares an identity law with a named operation, a separate native ordering constraint and an unrelated quantity. [The experiment](operations.c) instantiates the same IR three ways using the actual C kernel interface. One world runs the laws, one runs with operation checking and one uses the operation in place of the marked law. The test requires that the IR actually selects the operation.

## Observational compatibility

Let R be the exact range required at one boundary and E the candidate range. Three tests have different meanings.

1. **Overlap** means the two share at least one value. Disjointness shows a defect if both ranges must enclose a common result. Overlap cannot establish either inclusion.
2. **Enclosure** means R is a subset of E. This preserves all required possibilities. It can turn an entailed fact into an unknown one.
3. **Equality under observation** means each required projection gives the same answer. For a reader of the whole interval this requires E = R. For a reader asking whether all values are positive, both intervals must fall in the same class (positive, nonpositive or straddling zero).

For an operation required to enclose and to preserve a specified predicate, check both obligations. In a general system R itself may only enclose the true possibilities. Containing a proved enclosure suffices for coverage but can reject a tighter correct result. Comparing to a numerical reference checks equivalence to that reference at its stated precision. It does not prove the underlying physics.

The [operation check](../../include/quad/world.h) runs the laws and rejects disjoint outputs. That implements the stated diagnostic in [ADR 0029](../../docs/adr/0029-a-library-law-names-a-kernel-operation.md#6-the-result-with-the-mark-and-with-no-mark). The experiment uses all 45 nonempty integer intervals in [−4,4] as inputs. Here the identity law makes R exact.

| Operation | Rejected by overlap check | Failed enclosure | Changed interval | Changed positivity | Enclosed and preserved positivity |
|---|---:|---:|---:|---:|---:|
| Identity | 0 | 0 | 0 | 0 | 45 |
| Extend both ends by one | 0 | 0 | 45 | 9 | 36 |
| Keep the upper endpoint only | 0 | 36 | 36 | 20 | 9 |

The endpoint operation deliberately violates the kernel contract. A separate disjoint control returns 999 and the checked world reports `QW_EKERNEL` on the first finite input. The checked world keeps the law answer. To compare actual published results, the test also reads the direct world. On every accepted boundary the signed replica matched its own world.

Falling back to the law on failure of either enclosure or positivity preserved every requested positivity answer. This is an executable decision test with a reference, not a speedup. Without a cheaper certificate or a proved precondition, computing that reference can erase any benefit.

## Invalidation through native code

A native narrowing kernel reads low and high, then tells the network low ≤ high. Both slots have role `QK_IN`. The host logs a replacement of low. The settled lower bound of high changes from unbounded to seven without a base write to high. An observer that follows only source propagators keeps a stale answer. The test reproduces that error in a copy of the plan.

The prototype marks keys whose dependencies reach a kernel slot, a covered law or a selected operation output. It rereads each marked key on demand at every sample. It still skips the unrelated third key. This assumes all native effects pass through the declared bindings and legal host operations. Attaching an extra callback outside the compiled structure requires explicit invalidation or a new plan. This extension supersedes the original rejection of all native kernels in the [first observer](../observations/README.md).

**Decision.** Treat the operation's write rights, all possible dependencies and its observation guarantee as separate parts of the contract. A projection test authorizes only that projection at the tested boundary. If other interactions can consume the output, include their joint requirements and the successor contract before replacing a law.
