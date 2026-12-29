# Quadrilateral examples

Run the commands from the repository root. The [command reference](../docs/cli.md) lists the options for each form of `quad run`.

```sh
make all
build/quad check examples/ohm.quad
build/quad run examples/ohm.quad
```

## Start at the goblin fair

Follow [the beginner’s guide](../docs/getting-started.md) to build and run the [fair simulations](fair/).
Use one law to predict race times, connect two stocks through a pump and test a controller against a leak.
The haunted booth uses two traces to show what a reader can infer from incomplete evidence.

## Plan supper in Puddlewick

Follow the [village guide](../docs/village.md) to simulate six shifts before supper.
The [model](village/supper.quad) defines how jobs change four stocks.
The [C program](village/village.c) draws the weather and tests possible jobs in private copies of the village.
Change `fig.prefersGathering` in a copy of the model to see how Fig breaks a tie between two plans.

```sh
make -s village-example
build/village --seed 7 --depth 2 --explain
build/village --weather RDDRDR --depth 3
sh examples/village/survey.sh 2
```

| Option for `build/village` | Effect |
| --- | --- |
| `--seed N` | Use an unsigned 64-bit seed. The default is 1. Each shift has a one in three chance of rain. |
| `--weather PATTERN` | Supply six letters, `D` for dry and `R` for rain. Omit `--seed` with this option. |
| `--depth N` | Consider 1 to 6 shifts, including the current shift. The default is 2. |
| `--explain` | Show the proposed jobs, predicted scores and number of trial shifts. |
| `--model FILE` | Read a variant of `examples/village/supper.quad` with the same inputs, observations and job costs. |
| `--help` | List the options. |

The [survey](village/survey.sh) takes a planning horizon and an optional model path. It checks all 64 weather patterns.
If you build in another directory, set `VILLAGE` to the path of the executable.

## Pick an example

| Question | Source | Command or input |
| --- | --- | --- |
| What follows from two known quantities? | [Ohm's law](ohm.quad) | `build/quad run examples/ohm.quad` |
| Which law rules out a proposed value? | [Truck capacity](load-too-heavy.quad) | `build/quad check examples/load-too-heavy.quad` reports the contradiction. |
| How does a rate change a stock? | [Tank](tank.quad) | `build/quad transfers examples/tank.quad` lists the flows. |
| What triggers a switch between physical models? | [Room with two models](detail-room.quad) | Supply [the thermal types](thermal.quad) and schedule a change to `study.visible`. |
| Which dated answers change after a correction? | [Two registers](observation-history.quad) | [History trace](observation-history.trace) and [C client](observer.c) |
| Can two unknown bits both be true? | [Joint relation](../tests/data/observe/joint.quad) | Compare `--joint --input 0` and `--joint --input 1`. |
| Which operations can run on independent lanes? | [Connected components](../tests/data/observe/coupled.quad) | [Component trace](../tests/data/observe/coupled.trace) with `--policy composed --workers 3` |
| When can the runtime discard detail? | [Certified models](../tests/data/observe/models.quad) | [Switch trace](../tests/data/observe/models.trace) with `--policy fidelity` |
| Can a path cross a threshold between samples? | [Clock](../tests/data/observe/clock.quad) | [Predictions and measurements](../tests/data/observe/clock.trace) |
| When do readings identify an unknown state? | [32 Boolean registers](../tests/data/observe/chain.quad) | [Affine trace](../tests/data/observe/chain.trace) |
| When does a total need a full scan? | [Wrapping recurrence](../tests/data/observe/ring.quad) | [Site and total requests](../tests/data/observe/ring.trace) with `--policy auto` |
| Which pairs of threshold results can coexist? | [Mixed program](../tests/data/observe/mixed.quad) | [Quantity, affine and word requests](../tests/data/observe/mixed.trace) |
| What happens when the last support disappears? | [Global rules](../tests/data/observe/global.quad) | [Cross-partition join and retraction](../tests/data/observe/global.trace) |
| How does a corrected command affect a model switch? | [Authority and physical inputs](../tests/data/observe/acceptance.quad) | [Commit journal](../tests/data/observe/acceptance.trace) |

## Observe a change

The [Boolean declarations](../tests/data/observe/basic.quad) name a field and its inverse.
The two observations start unknown. Setting the field to true changes both.
A sample with no further input produces an empty revision.

```sh
build/quad run tests/data/observe/basic.quad --changes --until 2s --every 1s \
    --set flag.active=true@1s
```

Use `--observe signal` to select one observation. Use `--scan` in place of `--changes` to compare a full reread.

## Correct a reading

```sh
p=examples/observation-history
build/quad explain "$p.quad" --observe previous
build/quad run "$p.quad" --trace "$p.trace" --verify
make -s observer-example
```

The history stores three steps and permits edits to the last two.
The trace uses `correct 1 0 1` to replace the reading at step 1 on lane 0 with one.
Look for `revise` rows at ticks 2 and 5. The [client](observer.c) consumes the signed changes to reconstruct the joint answer.

## Run a trace or commit a journal

The trace and journal examples use matching `.quad` and `.trace` filenames in [the test data](../tests/data/observe/).
A reader asks about possible results. An authority chooses one successor and publishes a complete batch.

```sh
p=tests/data/observe
build/quad run "$p/joint.quad" --joint --input 1
build/quad run "$p/global.quad" --trace "$p/global.trace" --workers 4 --verify --quiet
build/quad run "$p/mixed.quad" --trace "$p/mixed.trace" --policy auto --verify
build/quad run "$p/acceptance.quad" --commit "$p/acceptance.trace" --verify
```

See [the observation guide](../docs/observations.md) for declaration syntax and guarantees.
Use [the CLI reference](../docs/cli.md#process-a-trace-or-journal) to interpret a request, a refusal or a revision.

## Read physical values

The table uses the coherent unit of each dimension. A `~` prefix marks a value between two steps of the field's scale.
A program with declared observations prints those results by default. Use `--show` to print specified cells.

## ohm.quad: a law works in every direction

A law relates voltage, current and resistance. Given any two, the world finds the third. Input intervals give an output interval.

```
$ build/quad run examples/ohm.quad
heater.voltage     50 V
lamp.current       0.12 A
sensor.voltage     0.95 .. 2.1 V
```

(The output has more lines. These are the values that the laws found.)

## load.quad: limits

An inequality is a law. The world finds how many crates fit on the truck, and how heavy one crate can be.

```
$ build/quad run examples/load.quad
order.crate_mass  <= 24.375 kg
van.crates        1 .. 78
```

## load-too-heavy.quad: a plan that cannot work

The compiler checks each instance against its laws. The 90 crates weigh 12.5 kg each. With a 25 kg pallet, the load reaches 1,150 kg and exceeds the 1,000 kg limit.

```
$ build/quad check examples/load-too-heavy.quad
examples/load-too-heavy.quad:15:1: error: the values of plan at the start contradict the law plan.limit: .load <= .capacity (plan.load = 1150 kg, plan.capacity = 1000 kg)
```

## thermal.quad and two-rooms.quad: change over time

Two rooms and a wall. A native kernel moves heat through the wall, and the energy of the two rooms together stays the same. The power through the wall is a law with an inner expression.

The energy is the state of a room, and the laws compute its temperature. So the type marks the temperature with `@derived`. An instance gives the temperature at the start, and the compile finds the energy:

```
living: #Room & { temperature: 303.15K, capacity: 10000J/K }
```

```
$ build/quad ir examples/thermal.quad examples/two-rooms.quad | grep -E "stock|derived"
  stock cellar.energy: %energy = 2931500
  derived cellar.temperature: %temperature = any
  stock living.energy: %energy = 3031500
  derived living.temperature: %temperature = any
```

```
$ build/quad run examples/thermal.quad examples/two-rooms.quad --until 30min --every 10min \
      --show living.temperature,cellar.temperature,wall.power
time [s]    living.temperature [K]  cellar.temperature [K]  wall.power [W]
0                           303.15                  293.15             100
600                    ~299.646901             ~296.653098         ~29.938
1200                   ~298.598143             ~297.701856          ~8.962
1800                   ~298.284165             ~298.015834          ~2.683
```

The wall has a setting of its kernel, `tolerance`. The type gives it a default with `*`, so an instance does not state it:

```
tolerance: *1pct | %ratio
```

An instance that states `tolerance: 5pct` gets that value. A default never changes a value.

## thermal.quad and house.quad: several phenomena

Three rooms in a row and the air outside, with three walls. The same types as the two rooms, in a second file.

```
$ build/quad run examples/thermal.quad examples/house.quad --until 6h --every 2h \
      --show kitchen.temperature,hall.temperature,bedroom.temperature,outer.power
time [s]    kitchen.temperature [K]  hall.temperature [K]  bedroom.temperature [K]  outer.power [W]
0                            298.15                293.15                   289.65               66
7200                    ~282.119285           ~281.336113               280.195559           ~28.18
14400                   ~276.642967           ~276.338011              ~275.893888          ~10.973
21600                   ~274.510498           ~274.391747              ~274.218804           ~4.273
```

## thermal.quad and heater.quad: a flow with no kernel in C

A heater in a room, and a wall to the air outside. The heater is an interaction with a rate: it moves energy into the room at the rate `power`. No kernel in C is necessary.

```
#Heater: #Phenomenon & {
    room:  #ThermalPort
    power: %energy / %time
    heat:  #Interaction & { sink: .room.energy, rate: .power, conserved: false }
}
```

The energy comes from outside the world, so the interaction says `conserved: false`. Without it, the compile gives an error: a forgotten `source` must not make energy from nothing.

```
$ build/quad run examples/thermal.quad examples/heater.quad --until 6h --every 1h \
      --show living.temperature,wall.power
time [s]    living.temperature [K]  wall.power [W]
0                           283.15             500
3600                   ~299.875038       ~1336.065
7200                   ~302.619355       ~1473.025
10800                  ~303.073338       ~1495.456
14400                  ~303.152208        ~1499.13
18000                  ~303.169641       ~1499.732
21600                  ~303.177011        ~1499.83
```

The room comes to the temperature where the wall loses the 1500 W of the heater: 30 K above the air outside.

## tank.quad: a rate that a law gives

A tank with a tap and a leak. The tap has a constant rate. A law gives the rate of the leak from the volume, so a fuller tank leaks faster.

```
speed: .outflow == .volume / .empties
tap:   #Interaction & { sink: .volume, rate: .inflow, conserved: false }
leak:  #Interaction & { source: .volume, rate: .outflow, conserved: false }
```

```
$ build/quad run examples/tank.quad --until 20min --every 2min --show tank.volume,tank.outflow
time [s]    tank.volume [m^3]  tank.outflow [m^3 s^-1]
0                           0                        0
120               0.140092738            0.00140092738
240               0.182503146            0.00182503146
360               0.195277914            0.00195277914
480               0.198991953            0.00198991953
600               0.199798391            0.00199798391
720               0.199957662            0.00199957662
840               0.199991532            0.00199991532
960               0.199998222            0.00199998222
1080              0.199999644            0.00199999644
1200              0.199999926            0.00199999926
```

The level comes to the inflow times the time constant: 0.002 m^3/s × 100 s = 0.2 m^3. Each interaction has a `tolerance` with the default 1 %. A smaller tolerance gives shorter steps and a smaller error.

The compiler reads from the law how strongly the leak follows the volume: one m^3 more gives 0.01 m^3/s more. That number is the gain of the leak, and the kernel keeps its step below half of the time constant (ADR 0024). `--show tank.leak.gain.source` shows the gain.

## thermal.quad and detail-room.quad: a room with two models

A room can have more than one model. The coarse model has one temperature. The fine model has four parts in a row, and a kernel moves heat between neighbors. One model is active, and the other has no state and costs no computation.

A model is a field with a type below `#Model`. The phenomenon names the model that is active at the start. A map moves the state from one model to another. A map can have a condition: the room is fine while somebody looks at it, or while it is warmer than a limit.

```
#DetailRoom: #Phenomenon & {
    west:   #ThermalPort              // the port of the active model
    spread: %temperature
    model:  *"coarse" | text          // the model that is active at the start
    visible: *false | bool            // an input of the application
    limit:  %temperature              // above this temperature the room is fine also when nobody looks

    coarse: #CoarseRoom
    fine:   #FineRoom

    refine:   #Map & { from: "coarse", to: "fine", evaluator: "native.room.refine",
                       when: .visible || .west.temperature > .limit }
    abstract: #Map & { from: "fine", to: "coarse", evaluator: "native.room.abstract",
                       when: !.visible && .west.temperature <= .limit }
}
```

The wall connects to `study.west`. It does not know which model is behind the port, and its law for the power follows a switch.

```
$ build/quad run examples/thermal.quad examples/detail-room.quad --until 20min --every 5min \
      --set study.visible=true@5min --set study.visible=false@15min \
      --show hall.temperature,study.coarse.temperature,study.fine.c0.temperature,study.fine.c3.temperature,door.power
time [s]    hall.temperature [K]  study.coarse.temperature [K]  study.fine.c0.temperature [K]  study.fine.c3.temperature [K]  door.power [W]
0                         303.15                        293.15                        unknown                        unknown             100
300                  ~300.885782                       unknown                    ~295.414216                     295.414218         ~54.715
600                  ~299.852832                       unknown                    ~297.502956                    ~295.724492         ~23.498
900                  ~299.294988                   ~297.005011                        unknown                        unknown         ~22.899
1200                 ~298.776488                   ~297.523511                        unknown                        unknown         ~12.529
```

At 300 s somebody looks at the room, and it becomes fine. Each part starts at the temperature of the whole room, and the energy of the room does not change. Then the part at the wall warms faster than the far part, so less power comes through the wall. At 900 s nobody looks, and the room becomes coarse again, with the energy of the four parts.

The limit of the study is 299 K, and the study does not get that warm. With a lower limit, the room becomes fine when it is warm, with no input:

```
$ build/quad run examples/thermal.quad examples/detail-room.quad --until 20min --every 5min \
      --set study.limit=296@0s --show study.refine.when,study.coarse.temperature,study.fine.c0.temperature
time [s]    study.refine.when  study.coarse.temperature [K]  study.fine.c0.temperature [K]
0                       false                        293.15                        unknown
300                     false                   ~295.414217                        unknown
600                      true                       unknown                    ~297.373659
900                      true                       unknown                    ~297.825027
1200                     true                       unknown                    ~297.953413
```

A condition has these parts (ADR 0022):

- a path to a field with the type `bool`: `.visible`
- a comparison of a path with an atom: `.door != "open"`
- a comparison of two quantities: `.west.temperature > .limit + 2K`
- the operators `!`, `&&` and `||`, and parentheses

A part can be unknown, for example a comparison with a field that has no value. An unknown condition changes nothing. `true || unknown` is true, and `false && unknown` is false.

A condition with an operator is a cell with the path of its field `when`, such as `study.refine.when`. The laws compute it, and `--show` can print it. A law can also give a name to a truth value:

```
busy: bool
laws: [ .busy == (.visible || .people > 0) ]
```

A program in C sets the input with `qw_input_set`. It can give a room or a type of room another condition, with `qw_override_condition` and `qw_override_type_condition`. That condition is a statement about one field, such as `qw_when_true("busy")`. The program can also switch a room with `qi_switch(ir, world, "study", "fine")`.

## thermal.quad and fire.quad: a reaction

A fire burns wood and heats a room. One amount decides both changes: the mass of wood that burns. A reaction has the rate one time, and each flow has a ratio. For each kilogram that burns, the stove loses one kilogram of wood, and the room gets the heat of one kilogram.

```
#Burn: #Reaction & {
    fuel: #Interaction & { ratio: 1, conserved: false }
    heat: #Interaction & { conserved: false }
}

#Stove: #Phenomenon & {
    ...
    speed: .burning == .wood / .life
    burn: #Burn & {
        rate: .burning
        fuel: { source: .wood }
        heat: { sink: .room.energy, ratio: .heating }
    }
}
```

```
$ build/quad run examples/thermal.quad examples/fire.quad --until 2h --every 20min \
      --show stove.wood,stove.burning,cabin.temperature
```

The fire burns fast at the start and slower as the wood goes. The room becomes warm, and then the walls lose more heat than the fire gives. At each time, the heat that the fire gave is the wood that burned times 15 MJ/kg.


## thermal.quad and plant.quad: a toy power plant, with a page that shows it

A coal power plant in one file. A feeder puts coal on the grate, the fire burns it in the furnace, tubes heat the boiler, the steam goes through the turbine to the condenser, and two cooling towers give the rest of the heat to the air. The rooms and the walls are the types of `thermal.quad`.

The fire starts small and grows. In a cold furnace only the part `pilot` of the coal on the grate burns. A warmer furnace lights more of the bed, and the coal that does not burn yet stays on the grate. So the heat of the fire starts near zero, goes above the feed for some minutes while the bed burns down, and then follows the feed.

```
warmth:   .warm == (.furnace.temperature - .cold) / .kindle
ignition: .alight == (.pilot + .warm) / (1 + .warm)
speed:    .firing == .alight * .bed / .life
```

The turbine is a reaction with two flows from the same stock. The part `efficiency` of the heat of the steam becomes electricity, and the rest goes to the condenser. A law gives the efficiency from the two temperatures, so a warmer condenser makes less electricity.

```
carnot: .efficiency == .quality * (1 - .cold.temperature / .hot.temperature)
rest:   .rejected == 1 - .efficiency

expand: #Expand & {
    rate:    .steam
    work:    { source: .hot.energy, sink: .generated,   ratio: .efficiency }
    exhaust: { source: .hot.energy, sink: .cold.energy, ratio: .rejected }
}
```

The [plant script](plant-view.sh) schedules five inputs with `--set` over ten simulated hours. It writes a diagram and charts to `build/plant-view.html`.

```
$ examples/plant-view.sh
wrote build/plant-view.html
```

On macOS, `examples/plant-view.sh --open` also opens the page in a browser.

The feeder starts, the fire grows, the valve opens, the fan of a tower fails and works again, the plant goes to half load, and then the bunker is empty. The page is `plant-view.html` with the table of `quad run` in it. It computes nothing about the plant.

## Four examples in other domains

The plant is about heat. The next four examples are of the same size, and each is about another thing: animals, a chemical plant, a satellite, and a tribe. They use the same few parts of the language: a stock, a law for a rate, an interaction, a reaction and a port. They use the supplied kernels.

## predators.quad: foxes, rabbits and grass

Grass grows in a valley. Rabbits eat the grass, and foxes eat the rabbits. A hill beside the valley has grass and rabbits and no foxes, and rabbits go through a pass between the two.

A kind can have a unit of its own. A count of animals is a quantity, and the compiler does not let a law add rabbits to foxes:

```
%rabbits: { base: "rabbit", scale: -3, conserved: true }
%foxes:   { base: "fox", scale: -3, conserved: true }
```

A hunt is a reaction. One amount decides two changes: the rabbits that the foxes kill. The herd loses them, and the foxes get cubs in proportion to them, with a ratio in fox/rabbit:

```
hunt: #Hunt & {
    rate:   .hunting
    killed: { source: .prey.animals }
    cubs:   { sink: .animals, ratio: .litter }
}
```

The pass moves rabbits from one herd to the other. Its interaction has a source and a sink, so no rabbit is lost or made on the way. It has the form of a wall between two rooms, with animals in the place of heat.

```
$ build/quad run examples/predators.quad --until 14600d --every 730d \
      --set valley.rain=0.4@5475d --set valley.rain=1@6205d --set trapper.effort=0.1@9125d \
      --show valley.grass,lowland.animals,upland.animals,foxes.animals
time [s]    valley.grass [kg]  lowland.animals [rabbit]  upland.animals [rabbit]  foxes.animals [fox]
0                      150000                      9000                      800                   60
63072000           172339.721                   9120.81                 3194.997               58.589
126144000          163870.704                 11487.142                     4060               73.488
189216000          165449.993                 10794.786                 4083.114              103.783
252288000          179152.794                  6741.599                 2794.252              108.895
315360000          185493.853                  4916.086                 1902.479               69.833
378432000           181357.52                  6379.226                 2213.227               43.605
441504000          167109.991                 10798.555                 3600.008               42.647
504576000            61707.59                 12401.055                 4744.936               67.694
567648000          172826.662                  8850.521                 3277.003               78.296
...
1009152000          131705.82                 18793.506                 6588.112              105.989
1072224000         160260.895                  11884.82                 4752.804              137.663
1135296000         179734.074                  6640.694                  2697.69               94.507
1198368000         178198.134                  7368.707                  2584.64                48.39
1261440000          160297.17                 12803.297                 4191.901               37.033
```

The run is 40 years, with a line for each two years. The rabbits and the foxes go up and down in turn, and one turn is about ten years. Many rabbits feed many foxes, and many foxes leave few rabbits. In year 15 the rain fails for two years, and the grass falls to a third. From year 25 a trapper catches one fox in ten in each season. Then the rabbits have better years, and the turns are larger.

## heat.quad and reactor.quad: a plant that makes ammonia

One molecule of nitrogen and three of hydrogen make two of ammonia, and the reaction gives heat. Two valves feed the gases from their tanks to a vessel with a hot catalyst. A condenser takes the ammonia to the product tank. A jacket with cooling water takes the heat away. The parts that hold heat and the paths between them are the types of `library/heat.quad`.

All masses are in one conserved kind. Each flow of the reaction goes from a gas to the ammonia, so the reaction makes no mass and loses none. The ratios are the masses for each mole:

```
#Synthesis: #Reaction & {
    nitrogen: #Interaction & { ratio: 0.028014kg/mol }
    hydrogen: #Interaction & { ratio: 0.006048kg/mol }
    heat:     #Interaction & { conserved: false }
}
```

The scarcer gas sets the pace, and a hotter catalyst is faster:

```
scarce: .pairs == .n2 * .h2 / (.n2 + .h2 + 1mol)
warmth: .hot == .vessel.temperature / .ideal
speed:  .active == (.hot * .hot) * (.hot * .hot) * .hot
pace:   .making == .active * .pairs / .contact
```

The operator runs the plant with `--set`. The comment at the start of `reactor.quad` has the full command.

```
time [s]    vessel.temperature [K]  coolant.temperature [K]  reactor.ammonia [kg]  product.gas [kg]
0                              300                      300                     0                 0
1800                   ~652.030411                     ~300                     0                 0
3600                   ~688.200154              ~335.920596           1.457822197      15.076942749
5400                   ~694.772726              ~337.773163             1.4534776      36.915490515
7200                   ~697.514541              ~338.128026           1.450476964      58.693499079
9000                   ~698.531525              ~338.258881           1.448687314      80.436724664
10800                  ~698.813401              ~338.300068           1.447359702     102.157021391
12600                  ~864.307801              ~304.376921           0.012401707     119.217758964
14400                  ~815.893203              ~303.306484           0.000000003     119.230160668
16200                  ~602.069256              ~329.874573           1.236780158     122.701835043
18000                  ~660.931453              ~333.586442           1.487348555     145.026329252
19800                  ~682.893221              ~336.368246           1.455261237     167.037018937
21600                  ~691.488704              ~337.438466           1.446911499     188.794928688
```

A heater warms the vessel for 35 minutes. Then the valves open and the pump of the jacket starts. The heat of the reaction keeps the vessel near 700 K, and the plant makes 44 kg of ammonia in each hour. At 3 hours the pump fails, and the vessel goes above 860 K. The operator closes the valves at 200 minutes. At 4 hours the pump works again, and at 260 minutes the valves open again.

## heat.quad and satellite.quad: a satellite and a ground station

A small satellite goes around the Earth in 95 minutes. For 36 minutes of each turn the Earth hides the Sun. A solar wing charges a battery, and the battery feeds a computer, a radio and a heater. The radio records data all the time and sends it down when the satellite is over the ground station.

The heat decides much of this:

- The wing is at 320 K in the light and at 190 K in the shadow. A hot cell makes less electricity.
- The body has a shield against the sunlight, and louvers that open when the body is warm.
- The battery pack has a heater with a thermostat. A cold battery gives less power.
- A hot radio sends slower.

The power that a surface radiates grows with the fourth power of its temperature:

```
glow: .lost == 5.670374e-8W/m^2/K^4 * .area * .emit
               * .part.temperature * .part.temperature * .part.temperature * .part.temperature
```

The electricity of the computer becomes heat in the body. The interaction has a source and a sink of the kind `%energy`, so no energy is lost between the battery and the body:

```
use: #Interaction & { source: .bus.charge, sink: .part.energy, rate: .drawn }
```

One turn, with a line for each ten minutes:

```
$ build/quad run library/heat.quad examples/satellite.quad --until 100min --every 10min \
      --show orbit.sunward,wing.temperature,battery.level,radio.stored
time [s]     orbit.sunward  wing.temperature [K]   battery.level  radio.stored [MB]
0                        1                   300     ~0.74074074                  0
600            0.789431167           ~318.583825    ~0.902988083           3.772275
1200           0.245796267           ~319.625239    ~0.976265178           0.392883
1800          -0.402115064           ~303.219731    ~0.980035122           6.632683
2400          -0.880057811           ~227.364043    ~0.922788537           17.70306
3000          -0.986982466           ~199.352542    ~0.859250439          29.432345
3600          -0.677649148            186.123487    ~0.796117162          41.284522
4200          -0.082634384           ~257.085889    ~0.877417752          53.153832
4800           0.547502647           ~314.761426    ~0.977488301          64.969925
5400           0.947196397              319.5028    ~0.985594531          76.521222
6000           0.946851879           ~319.785142    ~0.985400074          85.643068
```

`orbit.sunward` is 1 on the side of the Sun and -1 behind the Earth. The station is below the place that the satellite passes after 16 minutes, so the recorder is almost empty at 1200 s.

Twelve hours, with a line for each hour (the comment at the start of `satellite.quad` has the command, and the run needs about 20 seconds):

```
time [s]    wing.temperature [K]  bus.temperature [K]  pack.temperature [K]   battery.level  station.data [MB]
0                            300                  288                   288     ~0.74074074                  0
3600                 ~186.123378          ~282.423216           ~287.604689    ~0.796117162          30.715509
7200                  318.706486          ~288.273503           ~287.840701    ~0.984016589         141.692882
10800                ~318.569517           286.367054           ~287.035968    ~0.984428468         145.184648
14400                ~199.106085          ~273.212645            285.411397    ~0.975249568         258.570289
18000                ~319.612181          ~272.493124           ~282.650895    ~0.985539693         350.941683
21600                 299.798809           262.589636           ~281.698158     ~0.99731351         372.929698
25200                ~227.036117          ~267.451491            282.371777    ~0.983286369         486.297089
28800                ~319.741594          ~284.316698           ~284.113564    ~0.984970502         490.364642
32400                 194.378565          ~282.015147            286.104071    ~0.786170874         600.777742
36000                ~303.500891          ~316.729482            296.873117      0.98106655         604.951159
39600                ~319.722638          ~309.108589           ~296.711565    ~0.985769868          606.27922
43200                ~191.930592          ~286.664559            301.307151    ~0.829405095         609.812285
```

From 3 h to 7 h the computer is in a mode with little power. The body falls to 263 K, and the heater keeps the pack near 282 K. At 9 h a tear in the shield lets more sunlight in. The body goes above 310 K with open louvers, and the radio sends almost nothing. The station gets 9 MB in three hours. Before, it got 115 MB in each turn.

## tribe.quad and tribe.sh: hunters and gatherers, with storms

A tribe hunts game, gathers plants and catches fish. The people carry the food to a larder and eat from it. Well-fed people have more children, and hungry people die sooner. The game, the plants and the fish grow again, but slower when there are few of them. So the tribe grows until the land gives only enough food. With no storm, 20 people become 132 in about 100 years, and then the number stays the same.

The work for food is an interaction with a source and a sink. The food that leaves the land is the food that comes to the larder.

```
work:  .haul == .band.people * .share * .skill * .found * .calm / .day
carry: #Interaction & { source: .land.food, sink: .store.food, rate: .haul }
```

A storm is an input, `sky.storm`, from 0 to 1. In a storm nobody goes out for food. The storm wrecks huts, wets the food in the larder, and its lightning burns a part of the plants. People with no roof can die. The language has no random number, so a script draws the storms from a seed and gives them to the run with `--set`:

```
$ examples/tribe.sh 1
storms (strength@start, then 0@end): 0.79@1640d 0@1641d 0.94@1883d 0@1887d 0.48@3664d 0@3665d ...
time [s]    band.people [person]        band.fed  herds.food [kg]  groves.food [kg]  river.food [kg]  larder.food [kg]  camp.huts [hut]
0                             20    ~0.869565217            50000             70000            18000               400                4
157680000                 22.885    ~0.922263248        55570.043         73338.763        18731.629           814.518            6.293
315360000                 24.332    ~0.924182449        55359.809         74980.439         18654.97           889.789             7.25
...
1261440000                 49.49    ~0.905863152        49818.375         65098.259        17131.735          1428.702           12.164
1419120000                52.073    ~0.875679026        48569.828         52198.672        16837.571          1100.359            10.04
1576800000                59.641    ~0.907127767        47875.336         67048.144        16513.775          1747.627           18.118
...
3153600000               125.481    ~0.809964324        28704.449         48568.785        11429.918          1604.464           39.964
3311280000                 125.7    ~0.785956814        27358.203          44519.92        11244.024          1384.694           35.299
3468960000               116.287    ~0.802618357        29410.006          45805.49         12067.54          1418.583           30.109
3626640000               122.432    ~0.819249787        29806.712         49664.962        11729.212          1664.768           38.778
...
4730400000               129.655    ~0.792701365        26422.065         46972.144        10984.431          1487.386           41.646
```

The run is 150 years, with a line for each five years. A storm of four days comes just before year 45. The line of year 45 has fewer plants, less food and fewer huts. The line of year 50 has more huts than before. Three storms come between year 104 and year 109, and the tribe goes from 126 people to 116. Fifteen years later it has 128. Another seed gives other storms: `examples/tribe.sh 7`.

## Modeling choices in the four simulations

- The [tribe script](tribe.sh) generates storms from a seed. Kernel code can use the [runtime generator](../include/quad/random.h).
- A thermostat, louvers and a shadow use continuous factors such as `x / (x + 1)`.
  For a discrete model transition, use a `#Map` condition. For a named subject's lifetime, use [`#Lifetime`](../docs/observations.md#bindings-and-lifetimes).
- Arithmetic laws support addition, subtraction, multiplication and division.
  The reactor expresses a fifth power by multiplication.
- The satellite represents its position with two stocks. For an external question about a threshold over time, use [`#Timeline` and `#Crossing`](../docs/observations.md#continuous-interval-questions).
- Direct circular instance references fail during compilation. The camp connects to the tribe, and a camp interaction accounts for deaths in storms.
  Two-way finite feedback can use [an interaction with two ports](../tests/data/observe/feedback.quad).
- A port connection cannot impose a default on the connected field. In `tribe.quad`, the instance supplies `storm: 0`.
- A field cannot share a node through a port connection. The satellite marks the local field `@derived` and states the law `.louver.in == .part.temperature`.
- The cost of a step depends on which propagators run and which answers the reader requests.
  Use the [measurement guide](../docs/build.md#measure-production-execution) to compare workloads.
