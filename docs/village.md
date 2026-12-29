# Plan supper in Puddlewick

![Fig stirs the stew while Peg builds a bench. Pip the clockwork snail tests the seat.](figures/puddlewick.svg)

The mayor of Puddlewick climbs out of the slime tank at the [goblin fair](getting-started.md).
To thank the village for the rescue, he invites all nine residents to supper. There are six shifts left, no meals ready and no chairs.

Fig can cook. Peg can build benches. Both need the same firewood. **Can they give every guest a meal and a seat before the bell rings?**

In this Quadrilateral simulation, Fig and Peg are **non-player characters** (NPCs). A program chooses their jobs.
You will run the village, change the weather and test how far ahead the pair should plan.

## Run the village

Use the [same tools as the fair](build.md). Run the commands from the [repository root](https://github.com/chazu/quadrilateral) in one terminal.
You can run every experiment without writing C.

```sh
make -j6 build/quad build/village
v=examples/village
build/village --seed 7
```

```text
shift sky   Fig     Peg    baskets logs meals benches guests
    1 rain  pickle  chop         0    1     1       0      0
    2 dry   gather  chop         1    3     1       0      0
    3 dry   stew    build        0    1     5       1      3
    4 rain  gather  chop         1    2     5       1      3
    5 dry   pickle  build        1    1     6       2      6
    6 rain  pickle  build        1    0     7       3      7
Supper for 7 of 9.
```

Each row shows the weather, the jobs and the supplies **after** one shift.
The `guests` column counts how many residents could eat at that point. Nobody eats until the bell rings.

Two guests have empty plates. The mayor offers to draw a pickle on each plate.

### Where to find the rules

The [village model](../examples/village/supper.quad) tells Quadrilateral how jobs change supplies.
The [C program](../examples/village/village.c) draws the weather, tries jobs and chooses a plan.
The [survey script](../examples/village/survey.sh) tests every weather pattern.

Run `build/village --help` for the options. By default, the program uses seed 1 and plans two shifts at a time.

## 1. Share a woodpile

Fig and Peg each do one job per shift. Both start with empty hands. The woods and the pickle cellar never run out.

| Villager | Job | Needs at the start | Produces by the end |
| --- | --- | --- | --- |
| Fig | `gather` | Nothing | One basket of mushrooms |
| Fig | `stew` | One basket and one log | Four meals |
| Fig | `pickle` | Nothing | One pickle sandwich |
| Peg | `chop` | Nothing | Two logs in dry weather or one in rain |
| Peg | `build` | One log | One bench with three seats |
| Either | `rest` | Permission to stop | Nothing |

A sandwich counts as one meal. The mayor tried to count the two slices separately.

Open [`supper.quad`](../examples/village/supper.quad). The village has four **stocks**, amounts that change through transfers.
Each stock has a **kind** that specifies its unit and precision.

```quad
%wood:      { base: "log",    scale: 0, conserved: true }
%mushrooms: { base: "basket", scale: 0, conserved: true }
%food:      { base: "meal",   scale: 0, conserved: true }
%furniture: { base: "bench",  scale: 0, conserved: true }

#Woodpile: #Port & { logs: %wood }
```

At `scale: 0`, one unit is the smallest amount the stock can hold.
Different kinds let the compiler distinguish a basket from a bench.

### Connect the kitchen to the carpenter

A **port** gives another part of the model access to selected fields.
In `#Carpenter`, the line `pile: #Woodpile & { logs: .logs }` makes the port refer to the carpenter's own logs.

```quad
peg: #Carpenter & { logs: 0log, benches: 0bench, rain: 0, chop: 0, build: 0 }
fig: #Cook & {
    pile: peg.pile, baskets: 0basket, meals: 0meal
    gather: 0, stew: 0, pickle: 0
    prefersGathering: false
}
```

The line `pile: peg.pile` connects Fig to that port. The stove and the workbench both draw from `peg.logs`.
Check the model and inspect the transfers.

```sh
build/quad check "$v/supper.quad"
build/quad transfers "$v/supper.quad"
```

Find `cook.fire` and `work.plank`. Both rows name `peg.logs` in the `from` column.
One log can heat the pot or support a bench. The two rows tell you where to check for a conflict.

## 2. Cook the first pot by hand

A **reaction** describes several transfers that occur together at one rate.
The type `#Stew` describes the recipe for one basket of mushrooms.

```quad
#Stew: #Reaction & {
    caps:  #Interaction & { ratio: 1, conserved: false }
    fire:  #Interaction & { ratio: 1log/basket, conserved: false }
    bowls: #Interaction & { ratio: 4meal/basket, conserved: false }
}
```

The cook supplies the rate and the three endpoints.

```quad
    cook: #Stew & {
        rate:  .pots
        caps:  { source: .baskets }
        fire:  { source: .pile.logs }
        bowls: { sink: .meals }
    }
```

The two sources lose a basket and a log. The sink gains four meals.
`conserved: false` permits each transfer to create or consume its own kind. Fig still has to use a transfer to change a stock.

### Give the villagers two jobs each

One simulation second represents one shift. This keeps rates such as one basket per second exact.
A job stays on until you switch it off. Use `1` for on and `0` for off.

Copy this shell function into the terminal. It gives Fig and Peg their jobs at seconds zero and one.
The shell passes any extra options in `"$@"` to `quad run`.

```sh
puddlewick_shifts() {
    build/quad run "$v/supper.quad" --until 2s --every 1s \
        --set fig.gather=1@0s --set peg.chop=1@0s \
        --set fig.gather=0@1s --set peg.chop=0@1s \
        --set fig.stew=1@1s --set peg.build=1@1s "$@"
}
stocks=fig.baskets,peg.logs,fig.meals,peg.benches
puddlewick_shifts --show "$stocks"
```

| Time | Baskets | Logs | Meals | Benches |
| ---: | ---: | ---: | ---: | ---: |
| 0 s | 0 | 0 | 0 | 0 |
| 1 s | 1 | 2 | 0 | 0 |
| 2 s | 0 | 0 | 4 | 1 |

Fig burns one log and Peg uses the other. Four people can eat, but only three can sit.
Pip the clockwork snail tests the bench. His report consists of a damp stripe.

## 3. Spend the last log twice

Repeat the two shifts in rain. Try to predict the log count before you run the command.

```sh
puddlewick_shifts --set peg.rain=1@0s --show "$stocks"
```

| Time | Baskets | Logs | Meals | Benches |
| ---: | ---: | ---: | ---: | ---: |
| 0 s | 0 | 0 | 0 | 0 |
| 1 s | 1 | 1 | 0 | 0 |
| 2 s | 0 | **-1** | 4 | 1 |

Peg brings one log. Fig and Peg each use one. The village owes the forest a tree.

The model computes the transfers you requested. It has no rule that rejects a negative balance.
The `quad run` command lets you bypass the job checks in `village.c`.

### Watch the woodpile

An **observation** names a result that the program can read after the world settles.

```quad
logs: #Observe & { path: "peg.logs", kind: "%wood", mode: "quanta" }
```

`quanta` reports a range in the smallest units of the kind. Here both ends of the range agree.
Run the dry case again. Keep only the rows that withdraw or publish an answer.

```sh
puddlewick_shifts --changes --observe logs | grep '^[+-]'
```

```text
+ logs [0,0] %wood
- logs [0,0] %wood
+ logs [2,2] %wood
- logs [2,2] %wood
+ logs [0,0] %wood
```

A minus sign **before** `logs` withdraws the previous answer. The line `- logs [2,2] %wood` withdraws the answer “two logs.”
A negative stock would put the minus sign **inside** the brackets.

### Reserve materials before work starts

In [`village.c`](../examples/village/village.c), `allowed` checks both jobs against the same supplies at the start of a shift.

```c
if (j.fig == STEW && !s.baskets) return false;
if ((j.fig == STEW) + (j.peg == BUILD) > s.logs) return false;
```

Each comparison contributes zero or one in C. With one basket and one log, either job can start. Together they need two logs.
If Peg chops a log this shift, Fig can use it next shift.

## 4. Make the rain repeatable

Rain makes the forest road muddy. Peg can carry only one log home without losing a boot.

```quad
forest: .haul == .chop * (2 - .rain) * 1log / 1s
```

The model takes `rain` as an input. With `chop` on, a zero gives two logs per shift and a one gives one.
With `chop` off, both values give zero logs.

### Draw the weather

A **seed** is a number that lets you reproduce a sequence of random results.
The village program uses [Quadrilateral's random number library](../include/quad/random.h).
The `--seed` option on `quad run` alone does not set `peg.rain`.

```c
QRStream sky = qr_stream(seed, 1, "puddlewick.rain");
```

The stream has a name and a fixed identity, `1`, for this village.
At the start of each shift, the program uses its index `t`. The first shift has index zero.

```c
QRCursor c = qr_cursor(&sky, t);
bool rain = weather ? weather[t] == 'R' : qr_below(&c, 3) == 0;
```

If you supply a weather pattern, the program reads one letter. Otherwise, `qr_below` draws 0, 1 or 2 with equal probability.
Only zero means rain. Each shift has a one in three chance of rain.
Use either `--seed` or `--weather` in a run. The program rejects a command that specifies both.

The shift index selects the draw. Trying extra plans cannot use up the next shift's weather.

### Replay a wet afternoon

```sh
build/village --seed 7 >build/rain.txt
build/village --weather RDDRDR >build/replay.txt
cmp build/rain.txt build/replay.txt
```

`R` means rain and `D` means dry. The six letters run from left to right.
If `cmp` prints nothing and succeeds, the two runs match byte for byte.

Try `build/village --seed 2`. The weather is `RDDDRD` and all nine guests can eat.
Both days start with rain. In [step 7](#7-cancel-one-shower), change just one letter to isolate the effect of a single shower.

## 5. Choose the first jobs

The villagers use one **planner**, a program that compares possible sequences of jobs.
They share a goal. Each guest needs a meal and a seat.

The **planning horizon** is the number of shifts the planner considers, including the current shift.
Run a dry day with a horizon of two shifts.

```sh
build/village --weather DDDDDD --depth 2 --explain
```

Read the first `plan` line. Each pair names Fig's job first and Peg's job second.

```text
  plan gather/chop stew/build  guests=3 total=7
```

### Score a plan

At the end of each plan, the planner counts meals and seats. It caps each count at nine.

1. Prefer the plan with more `guests`. This is the smaller of the two counts.
2. If the guest counts match, prefer the larger `total`. This is the sum of the two counts.
3. If both scores match, keep the first plan the search found.

![After a dry start, two pickle sandwiches supply two guests. One pot of stew supplies three seated guests.](figures/puddlewick-jobs.svg)

The diagram gives the best second shift for each opening. Picking mushrooms delays the first meal. It lets Fig feed one more seated guest by shift two.

### Test a rainy start

```sh
build/village --weather RDDDDD --depth 2 --explain
```

Only one log arrives in shift one. The planner rejects `stew/build` for shift two.
Two sandwiches and a bench can serve two guests. A pot of stew without a bench serves none.

The default order for Fig is `stew`, `pickle`, `gather`. For each, Peg tries `build` before `chop`.
Fig rests after nine meals. After three benches, Peg rests if a log remains or Fig can rest.

## 6. Try a plan in a private world

Fig cannot taste four trial pots and still have all the mushrooms.
How can the villagers test a plan without changing the village?

The [C program](../examples/village/village.c), or **host**, compiles `supper.quad` once with `qi_compile`.
Then `qi_instantiate` builds several worlds from that same model. World zero holds the village.
Each later world holds one more shift of a trial.

### Follow one search

1. The planner reads four counts with `qo_read`. At the horizon it returns a score.
2. Otherwise, it saves a **snapshot**, a copy of the current world state, with `qw_snapshot`.
3. For each legal pair of jobs, it restores that snapshot into the next world.
4. It runs one trial shift there, then searches the remaining shifts from the result.
5. After the last pair, the planner frees the snapshot and returns the best plan.

These lines from `search` run one branch of the search.

```c
QWorld *next = v->worlds[level + 1];
check(qw_restore(next, bytes, len), "restore trial");
work(next, jobs, rain);
v->trials++;
/* The villagers expect dry weather on later shifts. */
Plan candidate = search(v, level + 1, depth, false);
```

The last line calls `search` again. It passes `false` for rain. The villagers know the current weather. They assume dry weather for later shifts.
Even if you supply all six letters, the search gets only the current report.

### Carry out the first pair

```c
int horizon = minimum(depth, SHIFTS - t);
Plan plan = search(&v, 0, horizon, rain);
Jobs j = plan.jobs[0];
work(live, j, rain);
```

The function `work` sets all six inputs with `qw_input`. It calls `qw_run` to advance one second, or 1,000,000 ticks on this clock.
All worlds use the same transfer rules.

Only the first pair of jobs runs in the village. The next weather report starts a fresh search.
With **receding horizon planning**, each decision accounts for the latest information. The horizon shortens when fewer shifts remain before supper.

The [world interface](../include/quad/world.h) defines how snapshots work. The [observation interface](../include/quad/observe.h) defines which results a reader can request.

## 7. Cancel one shower

The mayor asks the village weather bureau for a refund on shift four.
Compare the original day with a day that stays dry for that shift.

```sh
build/village --weather RDDRDR --explain
build/village --weather RDDDDR --explain
```

The two runs match through shift three. Both have five meals, one bench, one log and no mushrooms.
Even the proposed plans match. The villagers have no way to see the missing shower yet.

### Read the wet run

The numbered row shows what happened. The `plan` line below it shows what the villagers intended **before** that shift.
The score predicts the end of the plan.

```text
shift sky   Fig     Peg    baskets logs meals benches guests
    4 rain  gather  chop         1    2     5       1      3
  plan gather/chop stew/build  guests=6 total=15
    5 dry   pickle  build        1    1     6       2      6
  plan pickle/build pickle/build  guests=7 total=16
```

In shift four, Peg brings home one log. The villagers plan to use both available logs for `stew/build` in shift five.
That would give them nine meals and six seats.

At the start of shift five, the horizon reaches shift six. The villagers can compare two endings.

| Shift 5 | Shift 6 | Meals | Seats | Guests |
| --- | --- | ---: | ---: | ---: |
| `stew/build` | `rest/chop` | 9 | 6 | 6 |
| `pickle/build` | `pickle/build` | 7 | 9 | 7 |

After `stew/build`, there is no log for the third bench. A log from shift six would arrive too late.
The pair changes the plan and serves seven guests.

### Read the dry alternative

```text
shift sky   Fig     Peg    baskets logs meals benches guests
    4 dry   gather  chop         1    3     5       1      3
  plan gather/chop stew/build  guests=6 total=15
    5 dry   stew    build        0    1     9       2      6
  plan stew/build rest/build  guests=9 total=18
```

With one extra log from shift four, Fig can cook and Peg can finish both benches.
All nine guests eat. The rain in shift six makes no difference because Peg is building.

Change each final `R` to `D`. Check that the jobs and final counts stay the same.

## 8. Give Fig more time to think

Fig says a third shift of planning will solve everything. Peg writes the prediction on the workshop wall.
Test it on a dry day so the forecast is always right.

```sh
for depth in 1 2 3 4 5 6; do
    echo "Depth $depth"
    build/village --weather DDDDDD --depth "$depth" --explain |
        tail -n 2
done
```

| Horizon | Trial shifts | Guests at supper |
| ---: | ---: | ---: |
| 1 | 18 | 6 |
| 2 | 104 | 9 |
| 3 | 333 | 8 |
| 4 | 1,607 | 9 |
| 5 | 4,831 | 9 |
| 6 | 10,754 | 9 |

A **trial shift** is one call to `work` in a private world. Each run also has six real shifts.
The counts measure how much simulation the search requests. They do not measure elapsed time.

### Find the missing meal

```sh
build/village --weather DDDDDD --depth 3 --explain
```

![Each row gives Fig's plan before one shift. Fig postpones the stew from shift four to five to six.](figures/puddlewick-plans.svg)

With a horizon of one, only a sandwich produces an immediate meal from an empty kitchen.
With two shifts, Fig can gather mushrooms and cook. Two pots and one sandwich feed nine.

Before shift two, Fig plans to make stew in shift four. Each new search gives Fig another chance to put a sandwich first.
Fig finally cooks in shift six. Four sandwiches and one pot feed eight.

A longer horizon can give a worse result when the villagers reconsider their jobs every shift.
Peg leaves the prediction on the wall.

## 9. Let Fig break a tie

Fig likes the woods. A sandwich may be quick, but there are no birds in the pickle cellar.

Give Fig a preference. Keep the three-shift horizon, the weather and the recipe fixed.
**Can a preference change the outcome if it only breaks ties?**

### Declare the preference

In `#Cook`, the field `prefersGathering: bool` holds a true or false value.
The instance `fig` sets it to `false`. The model exposes that choice to the host.

```quad
preference: #Observe & { path: "fig.prefersGathering" }
```

The host reads `preference` once at the start of the day.
If it reads `true`, it tries `gather` before `pickle`. Fig still tries `stew` first.
The planner still takes a higher score whenever it finds one.

Save a copy with the preference reversed. Check that the observation reads `true`.

```sh
sed 's/prefersGathering: false/prefersGathering: true/' \
    "$v/supper.quad" >build/woods.quad
build/quad run build/woods.quad --observe preference
build/village --weather DDDDDD --depth 3 \
    --model build/woods.quad --explain
```

### Compare the plans before shift two

Both runs reach shift two with one sandwich, two logs, no mushrooms and no benches.
Read the second `plan` line in each run. The original comes first.

```text
  plan pickle/build gather/chop stew/build  guests=6 total=12
  plan gather/build stew/chop pickle/build  guests=6 total=12
```

If the villagers followed either plan through shift four, they would have identical supplies.
Count them by hand. Each plan leaves six meals, two benches, one log and no mushrooms.

They carry out only the first pair of jobs. In the second run, Fig starts shift three with mushrooms ready to cook.
By the bell, Fig makes two pots of stew and a sandwich. All nine guests eat.

**Why does Fig still make a sandwich first?** In shift one, both openings can serve three guests by shift three.
The best sandwich plan scores a total of nine. The best mushroom plan scores eight.
Fig's preference affects the tie in shift two.

## 10. Borrow a larger pot

The fair has a spare cauldron. Fig scrubs it three times. The duck insists on a fourth.

Return to the original village and seed 7. Try five meals per pot with a two-shift horizon.
Change only the `bowls` ratio in a **copy** of the original model.

```sh
sed 's|4meal/basket|5meal/basket|' "$v/supper.quad" >build/pot5.quad
build/quad check build/pot5.quad
build/village --seed 7 --depth 2 --model build/pot5.quad
```

You can also copy the file in a text editor. The line in `#Stew` should read as follows.

```quad
bowls: #Interaction & { ratio: 5meal/basket, conserved: false }
```

The `--model` option tells the host to compile that file. The search and the village both use the new recipe.
The host still requires one basket and one log for `stew`. If you change those costs, change `allowed` too.

### Predict the fourth shift

One guest still goes hungry. With six meals per pot, what will Fig do in shift four?

```sh
sed 's|4meal/basket|6meal/basket|' "$v/supper.quad" >build/pot6.quad
build/village --seed 7 --model build/pot6.quad --explain
```

| Meals per pot | Meals after shift 3 | Fig and Peg in shift 4 | Guests at supper |
| ---: | ---: | --- | ---: |
| 4 | 5 | `gather/chop` | 7 |
| 5 | 6 | `gather/chop` | 8 |
| 6 | 7 | `pickle/build` | 9 |

With seven meals ready, Fig can reach nine with two sandwiches.
Peg uses the last log to build a second bench, chops in shift five and builds the third bench in shift six.
Changing one recipe changed both villagers' jobs.

### Try six wet shifts

```sh
build/village --weather RRRRRR --model build/pot6.quad
```

Only six guests can eat. Check the last row. Nine meals sit on the table, but Peg finished only two benches.
The village council wants to know how often the larger pot works.

## 11. Test every weather pattern

Each shift can be dry or wet. Six shifts give 2 × 2 × 2 × 2 × 2 × 2 = 64 patterns.
For a day this short, you can run every pattern.

```sh
sh "$v/survey.sh" 2
```

```text
guests patterns weight
     6        8     27
     7       24    162
     9       32    540
   all       64    729
```

The first argument selects the horizon. The optional second argument names a model.
The [script](../examples/village/survey.sh) runs `build/village --weather` once per pattern. The planner sees only the current weather.

### Count patterns or calculate a probability

All nine guests eat in 32 of the 64 patterns. **Is the chance of success 50 percent?**

A dry shift has two possible draw results. Rain has one.
A **weight** counts how many sequences of draw results give a pattern. Start at one and double it for each `D`.

| Pattern | Dry shifts | Weight |
| --- | ---: | ---: |
| `RRRRRR` | 0 | 1 |
| `RDDRDR` | 3 | 8 |
| `DDDDDD` | 6 | 64 |

Six independent draws give 3 × 3 × 3 × 3 × 3 × 3 = 729 equally likely sequences.
The chance of success is **540/729, about 74.1 percent**.

### Compare recipes and preferences

```sh
sh "$v/survey.sh" 2 build/pot5.quad
sh "$v/survey.sh" 2 build/pot6.quad
sh "$v/survey.sh" 3
sh "$v/survey.sh" 3 build/woods.quad
```

Five meals per pot still give 540/729. Some days improve from seven guests to eight.
Six meals per pot give 702/729, about 96.3 percent. Eight patterns still leave guests hungry.

With three shifts of planning, the original preference never serves nine.
If Fig prefers gathering, 44 patterns succeed. Their combined probability is 648/729, about 88.9 percent.

These probabilities follow from the weather model. A survey of consecutive seeds could give different results.

## Stock the woodshed

The fair wants its cauldron back. Use the original model and the two-shift horizon.
Peg can store logs under the workshop roof before the first shift.

**What is the smallest reserve that guarantees supper for all nine guests?**

1. For six rainy shifts, count how many shifts Peg needs to build three benches.
2. Find the most meals Fig can make in six shifts with one pot of stew and sandwiches.
3. Change the initial `logs: 0log` in a copy of `supper.quad`.
4. Test all 64 weather patterns with the copy.

### Check your reasoning

Peg must spend three shifts building. In steady rain, the other three shifts bring home at most three logs.
The benches alone need all three.

One pot costs Fig two shifts, one to gather and one to cook. Four sandwiches in the remaining shifts give eight meals in total.
Fig needs at least two pots to feed nine. That requires two more logs.

**Any reserve below two logs fails in steady rain**, even if the villagers know the whole forecast.
The following runs check whether two logs suffice for this planner.

```sh
for n in 1 2; do
    sed "s/logs: 0log/logs: ${n}log/" "$v/supper.quad" >"build/log$n.quad"
    sh "$v/survey.sh" 2 "build/log$n.quad"
done
build/village --weather RRRRRR --model build/log2.quad
```

| Logs at the start | Patterns that serve nine | Weight of successful patterns |
| ---: | ---: | ---: |
| 0 | 32 of 64 | 540 of 729 |
| 1 | 56 of 64 | 702 of 729 |
| 2 | 64 of 64 | 729 of 729 |

Two logs are enough for every weather pattern under these rules. Try the same reserve with a three-shift horizon.

```sh
sh "$v/survey.sh" 3 build/log2.quad
```

All 64 days end with eight meals. The extra logs do not make Fig start cooking sooner.

The mayor asks Peg to carve a wooden plaque to celebrate.
Peg asks which of the two logs he has in mind.
