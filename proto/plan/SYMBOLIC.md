# 3. Symbolic and quantitative plans

Run `make plan` for the three research profiles. Each program selects one profile with its own step and observation contract.
The production CLI supports [mixed traces](../../docs/cli.md#mixed-traces).
A typed predicate can supply a finite command while affine and word components advance on the same clock.

```sh
p=proto/plan/examples/symbolic
for name in chain ring length bounds; do
    build/quad-plan explain "$p/$name.quad"
    build/quad-plan run "$p/$name.quad" "$p/$name.trace" --verify
done
```

## Affine relations

[Chain](examples/symbolic/chain.quad) declares one `#AffinePlan` and a Boolean phenomenon. The [shared recognizer](../observations/linear.c) projects each small law and checks affine identity. A state consists of x0 through xN. The y fields give the successor. The reader asks for `target` and exact full state when possible. It starts with every state.

Use `read 0` for a reading at the current time and `step 1:0` for a command and the following reading. Either bit can be `?`. An impossible observation fails before publication. [The evaluator](affine.c) maintains a point and a basis of differences. The independent verifier uses equations instead. It eliminates old state and branch variables, checks every surviving equation on the point and generators, then checks dimension. Both use the same recognized map. The [small-state comparison](../observations/AFFINE.md) also checks that representation against explicit candidate sets.

The 32-bit program has over four billion possible initial states. It needs 16 steps for the target and 31 for full identification under complete readings from the start. The commands alone never recover the full state. The compiled observer uses 504 bytes of belief storage here. It counted 560 visits to points or generators across 32 requests. A known state alone would occupy four bytes. The solver retains uncertainty and makes no claim to save work over an informed simulator.

## Wrapping integer polynomials

[Ring](examples/symbolic/ring.quad) names one `#Word32` relation in a `#WordPlan`. See [the law profile](../observations/INFERENCE.md) for taps and arithmetic. Initial site i has value seed+i. Use `step A B` for drive A(i+1)+B. Use `watch total`, `watch all`, `watch none` or `watch i`. Commands and results use unsigned 32-bit arithmetic. The output publishes snapshots.

[The planner](word.c) uses the inferred support for dirty sites, the total recurrence when proved and the replay depth for a shrinking spatial region. Unchanged drive permits skipping sites with unchanged operands. Whole demand or an unavailable proof keeps or restores the vector. The planner distinguishes sufficient bounds, persistent single-tap laws, unknown coupled laws and insufficient capacity. A bound permits replay only when it fits. The cache here accepts up to 64 steps. [The 63-step case](../observations/PRECISION.md) exercises the distinction.

At 4,096 sites the example certifies 11 commands and a closed total. The trace took 484 point updates under automatic evaluation versus 69,632 continuous updates. The largest numeric payloads were 2,144 and 40,960 bytes respectively. Payload includes the history allocation, live arrays and cone scratch, excluding metadata and the verifier. The full reference evaluates the original inherited equation separately at every site. These are work counts, not speed measurements.

The [short-ring test](tests/symbolic.sh) checks offsets of minus two and plus two at 3, 4, 5 and 19 sites. At four sites the two taps read the same physical value. The test starts at the largest unsigned word. It changes demand during 96 steps and exercises a closed sum, a scanned sum and a single tap. All 9,216 revisions across four methods agreed with evaluation of the source equality. A closed total now needs no traversal of the vector outside verification.

## Quantity intervals

[Length](examples/symbolic/length.quad) declares `#IntervalPlan` and typed [observation requests](../interfaces/MEASURE.md). Use `set PATH KIND LO HI` to supply an interval of whole quanta at fixed physical time. Use `read` to sample again. The planner checks the kind and refuses writes to derived fields. It uses the actual Quad world, dependency closure and signed replica checks. Verification compares complete rereads of that world. The tests also check independent expected values.

At scale −3 an input of one through three millimeters gives half the input in [0.0005,0.0015] meters. In [bounds](examples/symbolic/bounds.quad) the decimal reader changes from 0.25 to 0.5 and the integer reader stays at [0,1]. The incremental reader inspected eight values across five revisions, versus ten for a complete scan. The [native operation controls](../interfaces/OPERATIONS.md) explain why overlapping intervals cannot certify either projection.

Run `make plan-test affine precision operations`. The tests include omissions, contradictions, wrong kinds, capacity refusal, mixed demand, wraparound and comparison with the finite reference. No profile asserts that arbitrary numerical kernels obey its laws.
