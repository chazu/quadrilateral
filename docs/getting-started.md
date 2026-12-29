# Run the goblin fair with Quadrilateral

![Three clockwork snails approach the finish. The mayor waits above the slime tank.](figures/goblin-fair.svg)

Three clockwork snails race across a table. The first snail across the finish line tips the mayor into a tank of green slime.
The mayor wears a bathing cap under his crown. Your job is to get the tank ready in time.

Quadrilateral is a language for describing simulations. You write a text file that describes the parts of a world, their initial values and the laws that connect them.
The `quad` program has two main parts. The **compiler** checks the description and prepares the calculations.
The **runtime** runs the simulation and reports the values you request.

Use a text editor, a POSIX shell, GNU Make and a C11 compiler with `__int128` support, such as Clang or GCC.
You can complete the guide without writing C.

## Set up your work area

1. Open a terminal in the [Quadrilateral repository](https://github.com/chazu/quadrilateral). The top directory contains `Makefile` and `examples/`.
2. Build the command-line tool. See the [build guide](build.md) for compiler requirements.
3. Set `fair` to the directory that contains the example files.

```sh
make build/quad
fair=examples/fair
```

With the [supplied files](../examples/fair/), skip the save instructions.
To type or edit the examples, create an empty directory named `my-fair`. Set `fair=my-fair` and save each listing there.

Run all commands from the repository root in the same terminal.
`"$fair"` refers to your chosen directory. A trailing backslash continues a command on the next line.

### How a simulation works

1. **Describe the parts.** A type defines a record of named fields. An instance supplies values for one particular part, such as a snail or a pump.
2. **Connect the parts.** The compiler combines compatible declarations, checks units and connects fields. A law states a relationship between values.
3. **Settle the world.** The runtime applies the laws until they stop narrowing the possible values. A result can be a single value or a range.
4. **Advance time.** The runtime computes transfers, updates stored amounts and settles the laws again. It can take several internal steps between output rows.

The [race](#1-time-the-clockwork-snails) uses the first three steps. The [dunk tank](#2-connect-the-barrel-and-the-tank) uses all four.
At the [haunted booth](#6-investigate-the-haunted-bell), you will ask what the evidence permits when you miss part of the action.

## 1. Time the clockwork snails

The track is 120 centimeters long. Pip has a steady speed. Bolt has a recorded finish time.
Mist has a spring of uncertain strength. **When must the tank be ready?**

Save [`snails.quad`](../examples/fair/snails.quad).

```quad
#Race: #Phenomenon & {
    distance: %length
    speed:    %length / %time
    duration: %time
    travel:   .distance == .speed * .duration
}

pip:  #Race & { distance: 120cm, speed: 2cm/s }
bolt: #Race & { distance: 120cm, duration: 40s }
mist: #Race & { distance: 120cm, speed: >=2cm/s & <=4cm/s }
```

A **phenomenon** is a part of the simulated world. The `#` prefix names a type. Braces enclose a record. A colon separates a name from its definition.
The type `#Race` describes one snail's run at a constant speed. The names `pip`, `bolt` and `mist` identify individual runs.
The `&` operator combines compatible constraints by **unification**.
For example, `pip` combines the fields and law of `#Race` with two measurements.

The `%` prefix identifies a quantity kind, such as length or time. The dot in `.speed` refers to a field of this record.
The law named `travel` uses `==` to require equal values on both sides.
Leave one field unspecified so the runtime can infer it.

```sh
build/quad check "$fair/snails.quad"
build/quad run "$fair/snails.quad" \
    --show pip.duration,bolt.speed,mist.duration
```

```text
pip.duration   60 s
bolt.speed     0.03 m s^-1
mist.duration  30 .. 60 s
```

The `check` command reports errors in the source. The `run` command settles the laws. Use `--show` to select fields by their paths.

The same law gives Pip's duration and Bolt's speed. The unit `m s^-1` means meters per second.
Mist takes 30 seconds at 4 cm/s and 60 seconds at 2 cm/s. The two dots indicate an inclusive interval. The model supplies no probabilities for the times inside it.

**The winner finishes between 30 and 40 seconds.** Mist can finish at 30 seconds.
Even if Mist takes a full minute, Bolt finishes at 40 seconds.

### Try a false claim

In a working copy, give Bolt both `duration: 40s` and `speed: 2cm/s`.
Run `check` again. The compiler identifies `bolt.travel` because Bolt can cover only 80 cm in 40 seconds at that speed.
Remove the extra speed before you continue.

## 2. Connect the barrel and the tank

The race and tank are separate programs. Use the winning times to set the deadlines for the tank.

The mayor requires at least 60 scoops of slime. You have 120 scoops in a barrel and an empty dunk tank.
The pump moves two scoops each second. Predict the contents of both containers at 30 seconds.

Save [`slime.quad`](../examples/fair/slime.quad).

```quad
%slime: { base: "scoop", scale: 0, conserved: true }

#Hose: #Port & { amount: %slime }

#Vat: #Phenomenon & {
    amount: %slime & >=0scoop
    hose:   #Hose & { amount: .amount }
}

#Pump: #Phenomenon & {
    inlet:  #Hose
    outlet: #Hose
    speed:  %slime / %time
    move:   #Interaction & {
        source: .inlet.amount
        sink:   .outlet.amount
        rate:   .speed
    }
}

barrel: #Vat & { amount: 120scoop }
tank:   #Vat & { amount: 0scoop }
pump:   #Pump & {
    inlet: barrel.hose, outlet: tank.hose, speed: 2scoop/s
}
```

A **stock** is a stored quantity that changes through transfers. The kind `%slime` defines the unit `scoop`.
A scale of zero stores whole scoops. The constraint `>=0scoop` excludes negative amounts.

A **port** exposes fields to another phenomenon. Each vat's `hose.amount` and its own `amount` refer to the same stock.
The pump connects to the two hoses. Its `#Interaction` identifies the source, the sink and the rate of transfer.

```sh
build/quad check "$fair/slime.quad"
build/quad transfers "$fair/slime.quad"
build/quad run "$fair/slime.quad" --until 30s --every 10s \
    --show barrel.amount,tank.amount
```

The transfer list should show `barrel.amount` as the source and `tank.amount` as the sink.
The runtime uses a **kernel**, a calculation routine called `native.rate`, to move the slime.

| Time (s) | Barrel (scoops) | Tank (scoops) |
| ---: | ---: | ---: |
| 0 | 120 | 0 |
| 10 | 100 | 20 |
| 20 | 80 | 40 |
| 30 | 60 | 60 |

The option `--until 30s` sets the end time. The option `--every 10s` requests a row every ten seconds.
Each row accounts for all 120 scoops. The pump meets the earliest deadline exactly.

## 3. Repair the pump before the race ends

The fair has a green lamp. It lights when the tank holds at least 60 scoops.
An **observation** names a result that a reader can request. You can put it in a separate file and use it with the same simulation.

Save [`judge.quad`](../examples/fair/judge.quad).

```quad
ready: #Observe & {
    path:      "tank.amount"
    mode:      "at_least"
    kind:      "%slime"
    threshold: %slime & 60scoop
}
```

The lamp reads `tank.amount`. The threshold uses the same quantity kind as the stock.
The `at_least` comparison includes exactly 60 scoops. A range that spans both sides of the threshold gives `unknown`.

### Simulate a fault

A goblin unplugs the pump at 10 seconds to charge a kazoo. You reconnect the pump at 20 seconds and stop it at 30 seconds.

```sh
build/quad run "$fair/slime.quad" "$fair/judge.quad" \
    --until 40s --every 10s \
    --set pump.speed=0@10s --set pump.speed=2@20s \
    --set pump.speed=0@30s \
    --show barrel.amount,tank.amount --observe ready
```

`--set` schedules an input. The value before `@` uses the field's unit, so `2@20s` means two scoops per second starting at 20 seconds.
`--show` selects cells, the runtime's storage locations for field values. `--observe` selects the named result.

| Time (s) | Barrel | Tank | Lamp (`ready`) |
| ---: | ---: | ---: | --- |
| 0 | 120 | 0 | false |
| 10 | 100 | 20 | false |
| 20 | 100 | 20 | false |
| 30 | 80 | 40 | false |
| 40 | 80 | 40 | false |

### Choose the restart speed

At 20 seconds the tank needs 40 more scoops. Ten seconds remain.

1. Divide the missing amount by the available time.
2. Replace `pump.speed=2@20s` with `pump.speed=4@20s` in the command.
3. Run the command again. Check the lamp at 30 and 40 seconds.

Both rows should show 60 scoops in each container and `ready=true`.
Change the pump speed to control the stock. The runtime rejects an attempt to set `tank.amount` directly.

## 4. Find the leak

A rubber duck floats in the tank. Its beak hides a pipe that returns slime to the barrel.
The return rate increases as the tank fills. This is **feedback**. The amount in the tank affects the rate that changes that amount.

Save [`duck.quad`](../examples/fair/duck.quad).

```quad
#Duck: #Phenomenon & {
    inlet:        #Hose
    outlet:       #Hose
    timeConstant: %time
    flow:         %slime / %time
    leak: .flow == .inlet.amount / .timeConstant
    drain: #Interaction & {
        source: .inlet.amount
        sink:   .outlet.amount
        rate:   .flow
    }
}

duck: #Duck & {
    inlet: tank.hose, outlet: barrel.hose, timeConstant: 15s
}
```

The duck uses the same ports as the pump, in the opposite direction.
Supply both files to the compiler so it can resolve `#Hose`, `tank` and `barrel`.

```sh
build/quad transfers "$fair/slime.quad" "$fair/duck.quad"
```

Look for two transfers. Together they form a loop.

```text
barrel.amount  ---- pump.move ---->  tank.amount
barrel.amount  <--- duck.drain ----  tank.amount
```

The law `leak` divides the tank amount by 15 seconds. With 30 scoops in the tank, the duck returns two scoops per second.
At 60 scoops, it returns four. The pump must first fill the tank, then replace what the duck removes.

### Try stopping the pump

For this run the kazoo has its own battery. Run the pump at five scoops per second, then stop it at 30 seconds.

```sh
build/quad run "$fair/slime.quad" "$fair/duck.quad" \
    "$fair/judge.quad" --until 40s --every 1s \
    --set pump.speed=5@0s --set pump.speed=0@30s \
    --show barrel.amount,tank.amount --observe ready
```

At 30 seconds the tank holds 65 scoops. At 31 seconds it holds 61. At 32 seconds it holds 57.
The mayor might get a dry landing if Bolt wins.

## 5. Keep the lamp on

The judge checks the lamp at each whole second from 30 through 40. You need **11 true readings**.
Which of these three settings is the lowest that passes?

1. Repeat the duck run with `pump.speed=0@30s`.
2. Change only the last setting to `pump.speed=3@30s`.
3. Repeat with `pump.speed=4@30s`.

![Tank measurements at one-second intervals. Only the four-scoop setting keeps every check at or above 60 scoops.](figures/fair-tank.svg)

| Setting at 30 s (scoops/s) | Tank at 40 s | First failed check | Checks passed |
| ---: | ---: | --- | ---: |
| 0 | 33 | 32 s | 2 of 11 |
| 3 | 56 | 36 s | 6 of 11 |
| 4 | 63 | None | 11 of 11 |

The setting of four scoops per second passes every check. At 60 scoops, the pump and the duck move equal amounts in opposite directions.
At 63 scoops the duck returns 4.2 scoops per second. The level falls slowly as it approaches the balance point.

### Read only the changes

```sh
build/quad run "$fair/slime.quad" "$fair/duck.quad" \
    "$fair/judge.quad" --until 40s --every 1s \
    --set pump.speed=5@0s --set pump.speed=4@30s \
    --changes --observe ready
```

Look for the lines that start with `+` or `-`.

```text
+ ready false
- ready false
+ ready true
```

The first line supplies the starting answer. At 24 seconds the reader withdraws `false` and publishes `true`.
The header shows `tick=24000000` because each tick lasts one microsecond in this world.
The lamp stays on at every later sample. A header with `changes=0` means the answer still holds.

**Use the same sample interval for each comparison.** Each requested stop gives the runtime a boundary at which to compute the rate again.
The stock moves in whole scoops. With `--every 10s` this run reports 66 scoops at 30 seconds. With `--every 1s` it reports 65.
Both runs conserve 120 scoops. The sampled result alone cannot establish what happened between samples.

## 6. Investigate the haunted bell

At the next booth, a sliding puck rings a bell when it reaches mark 5.
The puck can move at most one mark per clock tick. It can wait or reverse direction.
A ghost claims it rang the bell and returned the puck to zero between two readings.

**Can both readings be zero if the bell rang?**

Save [`bell.quad`](../examples/fair/bell.quad).

```quad
puck: #Timeline & { low: 0, high: 0, rate: 1 }
bell: #Crossing & { timeline: "puck", level: 5 }
```

`#Timeline` gives the initial range and a bound on speed. `#Crossing` asks if the path reaches or exceeds the specified level.
The model allows every continuous path that satisfies the bound.

A **trace** is a text file with one request per line. Save [`bell.trace`](../examples/fair/bell.trace).

```text
predict 9 0 0
predict 10 0 0
predict 5 5 5
```

Each `predict` line specifies an end tick, a minimum final position and a maximum final position.
The first line asks about a return to zero at tick 9. All three questions start at tick zero.

```sh
build/quad run "$fair/bell.quad" --trace "$fair/bell.trace" --verify
```

Read the `+ bell` lines. The word `tentative` identifies a prediction. Here `--verify` compares the changes with a fresh reading of the world.

| End tick | Final position | Verdict | Reason |
| ---: | ---: | --- | --- |
| 9 | 0 | `excluded` | The round trip needs at least ten ticks. |
| 10 | 0 | `possible` | The puck can reach mark 5 at tick 5 and return. It can also stay at zero. |
| 5 | 5 | `forced` | Every permitted path reaches the bell. |

The ghost's story is possible in the second case. The evidence cannot prove it happened.
The two bounds in `first=0+[5/1,5/1]` both give tick 5. If the puck rings the bell during that round trip, it must do so at tick 5.

A prediction leaves the world clock alone. Check `tick=0` in the summary.
The field `safe=4` gives the last whole tick before the earliest possible contact without relying on a future reading.

## 7. Find the ghost under the hats

The ghost sits under the red hat. The blue hat is empty. The ghost stays still.
A lever either swaps the hats above the ghost or leaves them in place. You miss the first pull.

A **state** records the facts you need to determine what can happen next.
Here one Boolean field, `red`, describes the whole state. If `red` is false, the ghost must be under the blue hat.

Save [`ghost.quad`](../examples/fair/ghost.quad).

```quad
#Booth: #Phenomenon & {
    red: bool, blue: bool
    swap: bool, next: bool

    oneHat: .blue == !.red
    move:   .next == ((.red && !.swap) || (!.red && .swap))
}

booth: #Booth
game:  #Population & { lanes: 1, history: 3, edits: 2 }
hat:   #Register & {
    before: "booth.red", after: "booth.next", initial: true
}
lever: #Command & { path: "booth.swap" }
peek:  #Reading & { path: "booth.red" }

red:  #Observe & { path: "booth.red" }
blue: #Observe & { path: "booth.blue" }
```

The operators `!`, `&&` and `||` mean “not”, “and” and “or”.
The law `move` makes `next` equal to `red` when `swap` is false. It reverses `red` when `swap` is true.

| Declaration | Role in this game |
| --- | --- |
| `#Register` | Connect `red` before a pull to `next` after it. The initial value is true. |
| `#Command` | Supply the lever setting for a pull. |
| `#Reading` | Report whether the ghost is under the red hat after a pull. |
| `#Population` | Run one copy of the game. Keep three steps and allow corrections to the last two. |
| `#Observe` | Ask which hat contains the ghost. |

### Ask for all possible pairs

```sh
build/quad run "$fair/ghost.quad" --joint
```

```text
rows=2 before=2 commands=3 after=3 answers=6
tuple blue=1 red=0
tuple blue=0 red=1
```

Each `tuple` line gives one possible pair. The ghost can be under either hat because the query leaves the lever setting open.
It cannot be under both hats, and both hats cannot be empty. Two separate answers of “unknown” would lose that information.

## 8. Use a late reading

The second lever pull swaps the hats. A photograph of the first pull arrives after the second.
It shows the ghost under the red hat **immediately after the first pull**. Where is the ghost after the second pull?

Save [`ghost.trace`](../examples/fair/ghost.trace).

```text
watch 0
step ?:?
step 1:?
correct 1 0 1
```

1. `watch 0` selects the first copy of the game. The runtime calls each copy a **lane**.
2. `step ?:?` records an unknown command and an unknown reading.
3. `step 1:?` records a swap and no reading.
4. `correct 1 0 1` supplies reading 1 for step 1 on lane 0. The photograph supplies evidence about the past.

```sh
build/quad explain "$fair/ghost.quad"
build/quad run "$fair/ghost.quad" --trace "$fair/ghost.trace" --verify
```

`explain` assigns bit 0 to `blue` and bit 1 to `red`. A pair with blue true has number 1. A pair with red true has number 2.

The trace uses a **mask**, a number with one bit for each possible pair. Count from bit zero. Bit 1 has value 2 and bit 2 has value 4. When either hat is possible, the mask is 2 + 4 = 6.

| Revision | Tick | What you know | Mask after applying the changes |
| ---: | ---: | --- | ---: |
| 1 | 0 | Red at the start | 4 |
| 2 | 1 | Either hat | 6 |
| 3 | 2 | Either hat | 6 |
| 4 | 2 | Blue after the swap | 2 |

A **revision** is an update to the published answer. The trace prints the changes to the mask. For example, `+ lane=0 fields=3 tuples=2` at revision 2 includes the blue possibility alongside red.
The two `revise` lines at revision 4 withdraw blue from step 1 and red from step 2.

```text
revise step=1 tick=1 lane=0 remove=2 add=0
revise step=2 tick=2 lane=0 remove=4 add=0
```

**The ghost is under the blue hat.** The correction changes two answers while the clock stays at tick 2.
`--verify` checks the answers against continuous evaluation and a reader that applies just the signed changes.

To test the opposite result, change the final line in your copy to `correct 1 0 0`. The ghost should finish under the red hat.

## Run the rematch

Mist has a stronger spring. The top speed is 6 cm/s. The mayor wants another race.
Can you keep the lamp on for every possible finish check with the duck in the tank?

1. In a copy of `snails.quad`, change `<=4cm/s` to `<=6cm/s`.
2. Run the race calculation again. Find the earliest finish and the latest possible winning time.
3. Start the pump at five or six scoops per second. Reduce the rate to four at the earliest finish.
4. Check the lamp every second through the latest possible win. Check that the barrel and tank always contain 120 scoops in total.

### Check your solution

Mist can finish in 20 seconds. Bolt still finishes in 40 seconds. The judge makes 21 checks.

```sh
build/quad run "$fair/slime.quad" "$fair/duck.quad" \
    "$fair/judge.quad" --until 40s --every 1s \
    --set pump.speed=6@0s --set pump.speed=4@20s \
    --show barrel.amount,tank.amount --observe ready
```

| Starting rate | Tank at 20 s | Tank at 40 s | Checks passed |
| ---: | ---: | ---: | ---: |
| 5 scoops/s | 56 | 59 | 0 of 21 |
| 6 scoops/s | 67 | 62 | 21 of 21 |

The six-scoop start gives you time to fill the tank. The four-scoop setting keeps it ready.
The mayor asks for a towel.

### Design your own simulation

1. State a question with a result you can measure.
2. Choose the fields and their units. Mark the amounts that transfers must conserve.
3. Write one law or interaction. Check its result against a calculation you can do by hand.
4. Change one input at a time. Use the same sample interval for each run.
5. Declare an observation for the result. Decide which readings you need to justify it.

Try [the tank with a leak](../examples/tank.quad) or [the two rooms that exchange heat](../examples/heat-rooms.quad).
See the [example catalogue](../examples/README.md) for larger worlds, the [command reference](cli.md) for options and the [observation guide](observations.md) for the underlying guarantees.

Continue with [Plan supper in Puddlewick](village.md). Help two villagers share a woodpile, adapt to random weather and feed nine guests.
