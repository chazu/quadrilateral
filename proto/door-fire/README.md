# Door and fire trial

When the door opens, two rooms with identical coarse states can require opposite warnings. Refining at that moment can come too late. See the [protocol](PROTOCOL.md) for the criteria set before the first run. The study uses a game heat source and a shared clock. It does not simulate combustion chemistry or asynchronous scheduling.

## What happened

In the original trial, one hot cell can sit at the door or at the far wall. A closed door keeps the heat source off. Opening the door at 720 seconds adds heat at the doorway for 20 seconds. Both layouts and all policies have the same total energy at each sample. The full-detail reference gives a warning at 722 seconds and crosses the game's 320 K threshold at 728 seconds only in the near-hot, open-door layout. The far-hot layout and both closed-door controls stay passable.

| Policy in the near-hot, open-door case | First warning | First crossing | Fine kernel calls | Rate kernel calls |
|---|---:|---:|---:|---:|
| Fine through minute 20 | 722 s | 728 s | 1,244 | 1,244 |
| Refine when the door opens | None | None | 22 | 1,244 |
| Retain detail while the consumer might need it | 722 s | 728 s | 772 | 1,244 |
| Coarse with one retained location bit | 722 s | 728 s | 0 | 1,244 |

The authored switch reconstructs four equal temperatures from the mean. By the time the door opens, that mean has lost the original location. The demand policy keeps the original detail until the possible pulse ends. If only the 350 K consumer registers, its threshold is unreachable and the policy uses zero fine calls. With both consumers it uses 772 and preserves both outcomes.

These counts come from Clang function instrumentation with one-second sampling. They measure calls to two existing kernels. They do not measure application throughput or total work. The original zero-conductance fine kernel still runs when active.

The fourth arm is exploratory. It supplies the initial location bit from the layout and reconstructs the observed temperature from that bit and the public mean. It also uses the known initial temperatures, equal capacities, and a fixed input location. Quadrilateral did not discover the bit or derive the formula.

## Where the explanation broke

Allowing heat to move internally at 10 W/K changes the near-hot result. The fine reference warns at 739 seconds and never reaches 320 K. The demand policy matches the reference and gives the same false warning. The retained observer still predicts a crossing at 728 seconds. Refining at door opening stays silent, which earns a pass on the warning criterion despite differing from the reference.

This gives two independent tests for future work. First ask whether the consumer can infer its requested warning from a detailed history. Then ask which cheaper representation preserves the facts that inference needs. In this fixture, even an accurate instantaneous temperature cannot make a fixed warning threshold a reliable prediction of a future crossing.

## What the author supplied

The door, fire and readers compile from separate source files. An independent Claude session received the reader interface, port name and two thresholds. Its [one-line reader](second.quad) ran alone and alongside the first reader. It required no changes to the door or fire. The runner still registers its name and inspects its declared thresholds. This checks load-time composition for a second reader of the same type.

The host supplies the known event window, maximum heat pulse and possible hot-cell temperatures. The host chooses a schedule, and Quadrilateral executes its authored map conditions. This policy does not infer those bounds from arbitrary source. The closed-door control samples the undisturbed future. We did not test runtime invalidation of a cached minute-20 prediction.

Each matrix contains 48 runs and 64 reader outcomes. The two misses in the original matrix are the same person's warning, once alone and once alongside the second reader. Across both matrices, every run preserved the expected total energy at every one-second sample. The CSV files distinguish warning correctness from agreement with the reference. [Original results](baseline.csv) · [Moving-heat results](moving.csv)

## Reproduce

Run these commands from the Quadrilateral repository root on macOS with Xcode. On another system, use a matching Clang and llvm-profdata.

```sh
trial_build=$(mktemp -d)
make -s -j4 BUILD="$trial_build" CC=clang CFLAGS='-O2 -g -fprofile-instr-generate -fcoverage-mapping' "$trial_build/quad"
python3 proto/door-fire/run.py "$trial_build/quad" "$(xcrun -f llvm-profdata)" > "$trial_build/baseline.csv"
python3 proto/door-fire/run.py "$trial_build/quad" "$(xcrun -f llvm-profdata)" --conductance 10 > "$trial_build/moving.csv"
diff proto/door-fire/baseline.csv "$trial_build/baseline.csv"
diff proto/door-fire/moving.csv "$trial_build/moving.csv"
```
