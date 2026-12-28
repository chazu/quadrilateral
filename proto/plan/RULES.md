# 2. Computational primitives from declarations

The [research example](examples/rules.quad) runs six typed queries over one subscription with `quad-plan`.
The [production rules](../../docs/observations.md#typed-relations) support scalar and joint observations.
Use [`#Entail`](../../docs/observations.md#positive-feedback) for positive feedback into a world constraint.

```sh
make plan
p=proto/plan/examples
build/quad-plan explain "$p/rules.quad"
build/quad-plan run "$p/rules.quad" "$p/rules.trace" --policy composed --verify
```

Each `#Fact` names a declared observation and a ground arc on the dictionary a,b,c. Each visible lane with that selected field true contributes one copy. A dropped field or lane withdraws its contribution. Several observations can support one row. The compiler refuses a fact if any reachable set disagrees on its truth. Other fields can still represent alternatives. This conservative rule avoids making a definite commitment from ambiguous evidence.

A `#Rule` declares a join body and an execution contract. The [compiler](relate.c) unifies the body against ground triples. Shared paths enforce equality. The result fields declare projection. Authors can define another body, such as `#Reverse`, without adding a kernel. The compiler rejects unhandled equation records and unsupported contracts.

| Timing | Support | Result |
|---|---|---|
| once | count | The number of compatible ordered pairs including multiplicity |
| once | presence | Membership after consolidating all changes |
| closure | presence | The least positive closure, starting with the input set |
| next | presence | One join of the previous result with the previous input at each step |

A delayed result has no published rows before the first step. Its first join starts from identity. Later membership and field revisions leave it unchanged until the next step. A `#Pipe` consumes the membership of another result named by `from`. The planner orders same-boundary dependencies and rejects unresolved cycles. An explicit temporal edge reads a previous version. The closure operation handles its own positive recursion.

For counts, the compiled list of compatible triples evaluates the signed difference J(delta,old) + J(new,delta). For closure the [delete and rederive operation](../interfaces/recursion.c) removes affected proofs, then reconstructs from surviving support. All changes from a revision become visible together. The profile permits 16 fact declarations and eight queries. With at most 2²⁰ lanes there are at most 2²⁴ input supports. One output count cannot exceed 2⁴⁸. Signed 64-bit arithmetic also fits the intermediate differences. Pipes deliberately pass membership to bound the effects of composition.

## Evidence

`make plan-test` compares the five execution policies and checks the expected signed rows. At revision four the count for a to c decreases and membership remains. The temporal query gains a to c at that step. A same-time field change then removes support from the closure and the dependent query. Removing the last incoming support leaves a self-loop that cannot justify an incoming path.

The reference reconstructs all input counts from the checked observation view and evaluates the full table, closure or preceding set. It shares the compiled compatibility masks. [Independent predicates](../interfaces/PRIMITIVES.md) check the underlying join and recursive operations separately. The source tests also reject ambiguous facts, out-of-dictionary rows, unsupported proof counting and a same-time cycle. The profile excludes negative recursion and unrestricted proof counts.
