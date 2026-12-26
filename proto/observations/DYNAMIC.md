# Dynamic observation and exact refinement

**A changing observation set can drive exact model switches. A correct switch need not save work.** Run `make dynamic` from the root for the correctness cases or `make dynamic-bench` for those plus the cost sweep. The first also runs under `make test`.

## Contract

[focus.quad](focus.quad) declares five stable keys. The subscriber selects any subset at a settled boundary. The host compiles the subset of requests typed as `#FineWatch` and uses its intersection with demand to choose between two models. The public total is read through a model-dependent port. The midpoint and parity predicates require fine detail. The two metadata keys report actual binding and active model. A model switch can therefore change identity even with identical public truth.

Let A and B be the previous and requested key sets. For old state x and new state y, publish one signed difference

```text
D = O_B(y) − O_A(x)
```

- Retract the previous rows for A minus B, including unknown values.
- Read every new key in B minus A, even in a silent epoch.
- For retained keys, invalidate on a reachable base or guard change. On restore read all requested keys. Emit only actual replacements.

These cases partition the union of keys. Assuming the dependency closure covers changes and the selected evaluator supplies the exact requested values, adding D to the old view yields the new one. This also handles an empty subscription, a same-time demand change and a rewind. [watch.c](watch.c) checks revision continuity, ordering, prior values and final membership before replacing the replica. After loss, install a snapshot before continuing. A refusal occurs before the command, switch and publication. Ordinary host errors abort the harness.

## Why refinement works here

[dynamic.c](dynamic.c) executes a domain-independent affine relation over unsigned 32-bit words. For one-based index i, update xᵢ to a xᵢ + i b modulo 2³². The total S evolves by a S + b Σi. Both the total and midpoint observers read the high bit of their quantity. The audit asks for parity of the number of high bits set across all words.

| Policy | While fine detail is hidden | When detail returns |
|---|---|---|
| Always | Advance the whole vector | Read current state |
| Replay | Keep a vector checkpoint, update S and log commands | Replay up to 64 commands. Refuse after overflow |
| Compose | Keep a vector checkpoint, update S and two coefficients | Apply one vector transform |
| Project | Advance only S and the midpoint | Answer midpoint. Refuse audit |

For composition, the pending map (A,B) means the actual lane is A times its checkpoint plus i B. Starting from (1,0), update to (a A, a B + b). Substitution proves the invariant by induction for every command. If refinement coincides with a command, that command joins the composition before materialization. Only the settled endpoint is observed. Intermediate events would require a stronger contract.

The projected policy has a hard limit. Eight zero words and a vector beginning with 2³¹, 2³⁰, 2³⁰ followed by five zeros share a modular total and midpoint. Their high-bit parity differs. No algorithm using only those two retained values can always recover the audit. Both requests were refused. A new input could also invalidate the abstraction if the aggregate update depended on a hidden quantity.

The world and model-dependent ports use the existing runtime. The numeric evaluation, recovery policy and evidence live in the C host. The two constant policies keep the fine port bound. Model metadata reports the port selection, independently of how the host computes a value. Changes to the subscription select keys from an immutable catalog. The experiment assumes one local consumer of the world change log, no intervening observers of staged writes and paired host/world snapshots.

## Checks

A separate vector advances continuously using wider intermediate arithmetic. The oracle recomputes the sum, counts high bits and compares the full vector on materialization. It checks each ordered removal and addition, a replica and a downstream count of true values. Binding and model have their own policy-specific expectations.

All 32 × 32 old/new subset pairs ran for each full-capability policy, plus 16 × 16 for the restricted projection. This produced 9,984 checked revisions, 21,079 changed keys and 1,568 switches. The sequence exercises changes with and without an accompanying write. The subset sweep is exhaustive over demand pairs, not over numeric states. Additional checks cover incompatible membership, duplicate and missing frames, resubscription from a snapshot, restoration to an earlier time while widening, and replay at 64 and 65 commands. The benchmark validates 186,240 more revisions before timing the same workloads.

## Measured costs

Median process CPU microseconds per command over five runs, rotating policy order on a shared Xeon Platinum 8573C with GCC 14.2 at -O2. Each run uses 4,096 or 4,160 commands in whole cycles. Timing includes recovery, switching, world input calls, invalidation, log disposal, publication and replica application. Setup, the separate verification pass, downstream count and snapshot tests are excluded. Small differences are noisy.

| Words | Coarse then fine commands | Extra observation | Always | Replay | Compose | Project |
|---:|---|---|---:|---:|---:|---:|
| 16 | 1 then 1 | Midpoint | 0.407 | 0.866 | 0.878 | 0.429 |
| 1,024 | 1 then 1 | Midpoint | 0.956 | 1.347 | 1.054 | 0.406 |
| 1,024 | 64 then 64 | Midpoint | 1.028 | 0.923 | 0.660 | 0.413 |
| 16,384 | 1 then 1 | Parity | 14.588 | 14.477 | 9.649 | Refused |
| 16,384 | 64 then 64 | Parity | 14.671 | 14.478 | 8.730 | Refused |
| 16,384 | 64 then 1 | Parity | 10.232 | 10.937 | 0.531 | Refused |

At 16,384 words with one fine command in 65, always and replay both transform the vector 4,160 times. Composition transforms it 64 times. The parity scan still runs at each audit. With the midpoint workload, a separate 101-sample measurement of the first detailed boundary after 64 coarse commands gave median CPU costs of 8.417 µs always, 495.806 µs replay, 8.631 µs compose and 0.729 µs projected, including clock overhead. Replay moves the cost into the first detailed boundary.

The State object and allocated payloads occupy 65,584 bytes always, 66,096 replay, 65,592 compose and 48 projected on this build. This excludes allocator overhead, the shared plan, world, stream, snapshots and test oracle. Composition retains the full checkpoint plus eight bytes. The saving is CPU. Only projection discards the checkpoint, in exchange for narrower capabilities.

Prefer a sufficient projection when the question set is closed. Use a compact recovery map when it exists and avoided work exceeds switch cost. A replay budget alone cannot promise low latency. The next test should use a family whose coarse dynamics remain exact but whose hidden updates resist constant-size composition. Require a cost comparison with both continuous evaluation and the best known fixed projection before adopting a scheduler policy.
