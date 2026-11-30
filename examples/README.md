# Examples

Small contents that show what Quadrilateral does today. Build the tool, then run an example:

```
make
build/quad run examples/ohm.quad
```

The tool has three commands:

| Command | Result |
|---|---|
| `quad check FILE...` | The errors of a content, or a count of its parts |
| `quad ir FILE...` | The IR: kinds, cells, ports, propagators, kernels and dependencies |
| `quad transfers FILE...` | Each transfer of each kernel, and the interaction in source that states it |
| `quad run FILE...` | The value of each cell after propagation |
| `quad run FILE... --until 30min --every 10min --show a.x,b.y` | A table of values over time |
| `quad run FILE... --until 20min --set room.visible=true@5min` | The same, with an input of the application at a time |
| `quad run FILE... --until 20min --switch room=fine@5min` | The same, with a switch of a model at a time |

A value is in the coherent unit of its dimension. `~` before a value means that the value is between two steps of its scale.

## ohm.quad: a law works in every direction

A law is a relation, not an assignment. Give any two of voltage, current and resistance, and the world finds the third. A range gives a range.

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

The compile runs the laws with the values of each instance. It reports the law that the values contradict, with its values. 90 crates of 12.5 kg and a pallet of 25 kg are 1150 kg, and 1000 kg is the limit.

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

The operator sets the feed of coal and the steam valve with `--set`. A script runs ten hours with five inputs, and it makes a page with a diagram that moves with the time, and with charts:

```
$ examples/plant-view.sh --open
wrote build/plant-view.html
```

The feeder starts, the fire grows, the valve opens, the fan of a tower fails and works again, the plant goes to half load, and then the bunker is empty. The page is `plant-view.html` with the table of `quad run` in it. It computes nothing about the plant.

## Four examples in other domains

The plant is about heat. The next four examples are of the same size, and each is about another thing: animals, a chemical plant, a satellite, and a tribe. They use the same few parts of the language: a stock, a law for a rate, an interaction, a reaction and a port. None of them needs a new kernel in C.

The reactor and the satellite have parts that hold heat. Those parts are types of the kernel `heat`. The kernel exports its types, and an example refers to them with the name of the kernel (ADR 0029). No example copies a law of heat, and no command names a library file:

```
#Part: heat.#HeatStore
#Path: heat.#Conduction
```

`kernels/heat.quad` has the types and their laws.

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

## reactor.quad: a plant that makes ammonia

One molecule of nitrogen and three of hydrogen make two of ammonia, and the reaction gives heat. Two valves feed the gases from their tanks to a vessel with a hot catalyst. A condenser takes the ammonia to the product tank. A jacket with cooling water takes the heat away. The parts that hold heat and the paths between them are types of the kernel `heat`.

All masses are in one conserved kind. Each flow of the reaction goes from a gas to the ammonia, so the reaction makes no mass and loses none. The ratios are the masses for each mole:

```
#Synthesis: #Reaction & {
    nitrogen: #Interaction & { ratio: 0.028014kg/mol }
    hydrogen: #Interaction & { ratio: 0.006048kg/mol }
    heat:     #Interaction & { conserved: false }
}
```

The scarcer gas sets the pace, and a hotter catalyst is faster. `math.Min` gives the smaller of two values:

```
scarce: .pairs == math.Min(.n2, .h2)
warmth: .hot == .vessel.temperature / .ideal
speed:  .active == (.hot * .hot) * (.hot * .hot) * .hot
pace:   .making == .active * .pairs / .contact
```

A valve gives the flow that the operator asks for, but no more than the tank has:

```
throttle: .flow == math.Min(.setting, .from.gas / .drain)
```

The operator runs the plant with `--set`. The comment at the start of `reactor.quad` has the full command.

```
time [s]    vessel.temperature [K]  coolant.temperature [K]  reactor.ammonia [kg]  product.gas [kg]
0                              300                      300                     0                 0
1800                   ~652.030411                     ~300                     0                 0
3600                   ~695.789357              ~336.715006           1.460412153      16.025357135
5400                   ~699.134883              ~338.250112           1.459957607      37.929996596
7200                   ~700.784301              ~338.461078           1.459471893      59.825371736
9000                   ~701.537937              ~338.551137           1.459252317      81.715640497
10800                  ~701.881891              ~338.592154           1.459153197     103.603609435
12600                  ~863.095935              ~304.379564           0.011728774     120.361584569
14400                  ~814.785298              ~303.299694           0.000000003      120.37331334
16200                  ~615.367997              ~330.425643           1.441908928     124.796364141
18000                  ~664.671385              ~334.134209           1.475366504     147.124453181
19800                  ~685.331758              ~336.611177           1.464822313     169.161935207
21600                  ~694.532374              ~337.714495           1.461432623     191.105537469
```

A heater warms the vessel for 35 minutes. Then the valves open and the pump of the jacket starts. The heat of the reaction keeps the vessel near 700 K, and the plant makes 44 kg of ammonia in each hour. At 3 hours the pump fails, and the vessel goes above 860 K. The operator closes the valves at 200 minutes. At 4 hours the pump works again, and at 260 minutes the valves open again.

## satellite.quad: a satellite and a ground station

A small satellite goes around the Earth in 95 minutes. For 36 minutes of each turn the Earth hides the Sun. A solar wing charges a battery, and the battery feeds a computer, a radio and a heater. The radio records data all the time and sends it down when the satellite is over the ground station.

The heat decides much of this:

- The wing is at 320 K in the light and below 190 K in the shadow. A hot cell makes less electricity.
- The body has a shield against the sunlight, and louvers that open when the body is warm.
- The battery pack has a heater with a thermostat. A cold battery gives less power.
- A hot radio sends slower.

The shadow of the Earth is an `if` block (ADR 0031). A law in a block holds only while the condition of the block is true:

```
if .sunward >= .edge { light: .sun == 1 }
if .sunward < .edge  { dark:  .sun == 0 }
```

The run finds the time at which the satellite passes the edge of the shadow, and the power of the wing changes at that time.

The thermostat of the heater is a band. `math.Clamp` keeps a value between two limits:

```
#Band: {
    in:   %temperature @derived
    from: %temperature
    to:   %temperature
    out:  %ratio
    span: .out == math.Clamp((.in - .from) / (.to - .from), 0, 1)
}
```

The heater gives its full power below 272 K and none above 284 K. Between the two, the power falls on a straight line. Content with a block or with such a function always runs with the group step (`--group`). That step method reads the laws over the path of a step.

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
$ build/quad run examples/satellite.quad --until 100min --every 10min \
      --show orbit.sunward,wing.temperature,battery.level,radio.stored
time [s]     orbit.sunward  wing.temperature [K]   battery.level  radio.stored [MB]
0                        1                   300     ~0.74074074                  0
600              0.7889742           ~318.575217    ~0.903178955           3.764593
1200           0.245387156           ~319.740217     0.976325125           0.404584
1800          -0.401486772            ~312.62059      ~0.9829771           6.675915
2400          -0.878447539           ~225.730082    ~0.919320612          17.750803
3000          -0.985402676           ~198.686266    ~0.856116534          29.480394
3600          -0.676162662             185.72343    ~0.793212184          41.332503
4200          -0.082442923            ~261.00652    ~0.878742023          53.201519
4800           0.546278291           ~315.360832    ~0.977706437          65.016848
5400           0.944838743           ~319.541892    ~0.985716162          76.565619
6000           0.945053918           ~319.791107      ~0.9855297          85.689002
```

`orbit.sunward` is 1 on the side of the Sun and -1 behind the Earth. The station is below the place that the satellite passes after 16 minutes, so the recorder is almost empty at 1200 s.

Twelve hours, with a line for each hour (the comment at the start of `satellite.quad` has the command, and the run needs about 12 seconds):

```
time [s]    wing.temperature [K]  bus.temperature [K]  pack.temperature [K]   battery.level  station.data [MB]
0                            300                  288                   288     ~0.74074074                  0
3600                   185.72365           283.020549           ~287.020839    ~0.793212244            30.6674
7200                 ~319.817091          ~287.950254            286.826906    ~0.984423227         141.660793
10800                ~318.718304          ~286.570385            285.897724    ~0.984551998         145.140654
14400                 198.471471           ~274.08322           ~284.058605    ~0.975923481         258.521749
18000                ~319.643479           ~272.88628           ~282.746159    ~0.985687521         349.823764
21600                 301.987949          ~262.896613            ~282.03082    ~0.997261539         372.882272
25200                ~225.369638           ~267.69897           ~282.597514    ~0.982171477         486.249813
28800                ~319.754883           284.872322           ~283.745011    ~0.985266378         490.313804
32400                 181.639402          ~282.450738            284.464973     ~0.76206643         600.727668
36000                ~313.041457          ~318.594491            ~295.86313    ~0.983751014         601.335914
39600                ~319.757269          ~309.214288           ~296.176389    ~0.985740739         602.640454
43200                ~191.457647           286.499344             301.07656    ~0.825597896         603.398464
```

From 3 h to 7 h the computer is in a mode with little power. The body falls to 263 K, and the heater keeps the pack near 282 K. At 9 h a tear in the shield lets more sunlight in. The body goes above 310 K with open louvers, and the radio sends almost nothing. The station gets 3 MB in three hours. Before, it got 115 MB in each turn.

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

## What the four examples do in another way, because the language lacks a part

Each point has the way that the examples use now.

- **No random number in source.** The script `tribe.sh` draws the storms. The runtime has a generator for kernels (ADR 0002), and source cannot reach it.
- **A switch that moves its own value needs a band.** A law in an `if` block holds while a condition is true (ADR 0031), and the shadow of the Earth in `satellite.quad` is one. But a thermostat with one limit warms its part back over the limit, and then it switches again at each step. The run stops with the message "the condition ... of an `if` block changes at almost each step". So the thermostat, the louvers, the cold battery and the hot radio are bands. `math.Clamp` gives a value that goes from 0 to 1 on a straight line between two temperatures. The type `#Band` in `satellite.quad` is one. A switch with two limits needs memory, and source has none yet (`quad-50j`). Source also cannot state a phenomenon that exists only while a condition holds (`quad-ijx.7`).
- **Few functions.** A law has `+ - * /`, and `math.Min`, `math.Max`, `math.Clamp` and `math.Abs` (ADR 0031). A power is a product of the same value, and the law of Arrhenius is a fifth power. No law has a square root, an exponential or a sine.
- **No clock.** A law cannot read the time. The place of the satellite is two stocks that turn around each other.
- **Two phenomena cannot each connect to the other.** The message is "instance band refers to itself". In `tribe.quad` the camp connects to the tribe, and the deaths in a storm are an interaction of the camp.
- **A port cannot show a field with a default.** The message is "adds a constraint to it". In `tribe.quad` the instance gives `storm: 0`.
- **A field cannot share a value that is behind a connection.** `louver: #Band & { in: .part.temperature }` is an error. The field has the mark `@derived`, and a law gives it the value: `.louver.in == .part.temperature`.
- **A world with many laws is slow.** The satellite has about 300 laws and propagators, and each step of the orbit runs many of them. Twelve hours of the satellite need 12 seconds. With soft switches in the place of `math.Clamp`, it had about 650, and it needed 18 seconds. Ten hours of the plant, with 123 laws and kernels, need 3 seconds.
