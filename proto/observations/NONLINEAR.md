# Nonlinear observation and refinement

[nonlinear.c](nonlinear.c) reuses the typed [five-key catalog](focus.quad), the world and the signed replica checks of the [affine experiment](DYNAMIC.md). Run `make nonlinear` for the checks and `make nonlinear-bench` for the timing sweep. The checks also run in `make test`. A C host executes the numeric law and recovery policy. The Quadrilateral world supplies model switching, bindings, settlement and invalidation. The compiler does not infer the recovery proofs below.

## Three independent obligations

**Can the summary advance?** The state is a periodic ring of N unsigned words with synchronous updates modulo 2³². A command supplies a and b. With indices starting at one, each update reads the previous left neighbor L, value X and right neighbor R.

```text
F(L,X,R) = g (X + LX − XR) + ai + b
S'       = g S + a N(N+1)/2 + b N
```

Summing cancels every neighbor product once in each direction. The host maintains the full modular total S and publishes its high bit. A point request reads the high bit at zero-based index floor(N/2). An audit asks for parity of all high bits. Model and binding identify the actual representation selected in the world. The independently written oracle transfers quantities across edges and recomputes S from all words.

An optional command adds each old X² locally. All-zero state and a state starting with 32768, −32768 and otherwise zero share the same total. With zero forcing, adding the squares makes their new totals differ by 2³¹, flipping the observed bit. Before a square command the host recovers the old ring, even if only the total is requested. A richer summary could support this law. The counterexample rules out the total alone.

**Can hidden detail be recovered?** At gain g=2, suppose two arbitrary starting rings run under identical ordinary commands. If their words agree modulo 2ᵏ, sums and products preserve that agreement. Multiplication by two makes the next words agree modulo 2ᵏ⁺¹. Start at k=0. After 32 steps every word is identical modulo 2³². Keeping just those commands then suffices to recover the ring from a zero seed. This is exact finite-word arithmetic. It implies no such bound for real-valued systems.

The bound is tight. Place an isolated one at the midpoint or elsewhere and use zero forcing. At step 31 the midpoint high bits still differ. At gain one an isolated high bit persists forever. With that gain the implementation keeps the checkpoint and replays before overflowing its 32-command log. It never uses the gain-two shortcut. A square command begins a fresh recovery interval.

**Can changes be added independently?** For simultaneous edits dL, dX and dR, summing three effects each evaluated on the original state omits g dX (dL − dR). Expanding the polynomial proves that adding this term gives the exact finite difference. Among 8,192 ordered neighborhood edits including identities over {0, 1, 2³⁰, 2³²−1} and two gains, independent effects got 4,968 words and 2,926 high bits wrong. The corrected formula had zero differences. This is a separate algebra check. The streaming implementation evaluates requested endpoints exactly and publishes their signed difference. It does not linearize the numeric evolution.

## Recovery strategies

| Method | Work while hidden | Work on demand |
|---|---|---|
| Eager | Update the full ring | Read the midpoint or scan for parity |
| Defer | Advance S and maintain the checkpoint or sufficient command suffix | Recover the whole ring for either question |
| Local | Same as defer | Recover a point from its dependency cone. Recover the full ring for parity or a square command |
| Strip | Advance S and a fixed 63-word window at gain two | Read the center. Reject audit and square commands before mutation |

At depth h a point depends only on sites within distance h. Evaluate the shrinking rows of lengths 2h−1, 2h−3, …, 1 for h² cell updates, at most 1,024. Wrapped indices preserve the site-specific forcing on small rings. The strip instead advances indices −31 through 31 relative to the midpoint, substituting zero beyond its boundary. An arbitrary outside value takes 32 steps to reach the center. Each step adds one bit of agreement. Thus outside values cannot affect the center at gain two. This guarantee covers a single fixed location. The strip need not preserve the true boundary values.

A local fine request can be satisfied without materializing the ring. Publication follows the requested set, including removal of dropped keys and initial reads of added keys. The oracle checks every signed change, membership, replica and downstream true count, along with the full modular total, any requested point word and each materialized ring. Metadata has separate policy-specific expectations. Across three ring sizes, two gains and three general policies the sweep covers all 1,024 ordered subset pairs in each run, with 57,096 revisions, 120,263 changed keys and 9,456 switches. The strip has 512 separate checks. The 41 timed combinations have a separate 41,984-command verification pass and final full recovery checks for the three general policies.

## Measured tradeoffs

Median CPU microseconds per command for 16,384 words, using the total continuously. Numbers in the demand columns are periods in commands. A dash means disabled.

| Gain | Point | Audit | Square | Eager | Defer | Local | Strip |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 2 | 1 | – | – | 11.925 | 10.838 | 1.610 | 0.445 |
| 2 | 8 | – | – | 11.213 | 11.190 | 0.587 | 0.357 |
| 2 | 8 | 128 | – | 11.449 | 11.197 | 3.380 | unsupported |
| 1 | 8 | 128 | – | 10.907 | 11.131 | 11.016 | unsupported |
| 2 | – | 8 | – | 11.867 | 11.567 | 11.351 | unsupported |
| 2 | 8 | – | 8 | 16.040 | 15.313 | 15.892 | unsupported |
| 2 | 8 | – | 128 | 10.893 | 10.761 | 3.433 | unsupported |

For a point every eight commands and audit every 128, local recovery at gain two made 256 full passes over 1,024 commands. At gain one it made 1,024, including 24 log flushes. With gain two and audits every eight steps, every deferred step must be replayed by these implementations. Small workloads also reverse the result. On 128 words with a point every command, local took 1.681 µs versus 0.531 µs eager.

After 64 aggregate-only commands at gain two, a midpoint request without a new command cost 2.373 µs median locally versus 305.198 µs deferred and 0.929 µs eager. For a whole-ring audit local cost 339.386 µs versus 5.724 µs eager. With buffers released the local numeric state occupied 312 bytes. Its peak was 131,384 bytes versus 131,128 eager and 560 for the strip. Minimum retained size does not bound peak allocation.

GCC 14.2 at -O2 on a shared Xeon Platinum 8573C. Five runs per schedule with rotating policy order and 1,024 commands each. Separate widening timings use 101 samples. Timing includes world switching, recovery, log maintenance, publication and replica application. Initialization, independent checks and terminal verification are excluded. Bytes count the ring record and allocated payloads, excluding the world, stack temporaries, allocator overhead and verification storage. Treat small timing differences cautiously.

Prefer a fixed projection when future demand is known. For changing demand, estimate local work and full recovery frequency separately. Check whether every intervening law preserves the summary and whether discarded detail has a reconstruction proof. When either guarantee fails, retain evidence or force recovery before publishing.
