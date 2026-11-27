# Open problems of the new step method

Date: 2026-11-27. Branch: `implicit-lab`. This file is the work list. An ADR changes only after a fix ships, or after a decision not to ship one.

The proposed solution has two parts: the new step method (ADR 0027) and 18-digit parts of a law (ADR 0028). No known case gives a wrong result. The open problems are speed, missing coverage, and the fact that no independent check has attacked it yet.

## The problems

| # | Problem | Best guess for the cure | How sure | State |
|---|---|---|---|---|
| A | Three inputs with many decimals never finish | ADR 0028. Finer decimals end the stall in a test with fixed limits. | High for the cause. The 18-digit form is not built. | In work (step 1) |
| B | The plant is 6 times slower | Read only the laws that changed: today all laws run about 6 times for each step. Add a faster division. | Medium. Not measured. | In work (step 3) |
| C | Walls and other parts in C are outside the method. This costs the heater, the pipe and the plant most of their steps. | A wall reports its rate to the stepper (ADR 0009 section 9). | Medium to high. Not built. | Open (step 2) |
| D | Smooth runs take about 1000 steps where the rate kernel takes about 150 | Accept it for now: the runs are more exact. A larger tolerance gives fewer steps. A method of the second order can come later. | High that it is only cost. | Parked |
| E | The input with two ponds takes 110000 steps, 10 times the expected count | Not known. It needs a look. | Low. | Open |
| F | Models that switch are only partly supported | Build work. No known design question. | Medium. | Open |
| G | A group of 100 stocks is slow to solve | A sparse solve. | High. Not urgent. | Parked |
| H | No independent check has attacked the new method | Decided on 2026-11-27: no hunt. Each step gets a test for regressions and for speed. | | Decided |

Two smaller points need no work now:

- A stock of whole pieces is at 49 or at 51 around a balance of 50 (`quad-txi`).
- ADR 0027 and ADR 0028 go in together. Finer decimals make the rate kernel very slow on the heater input (1603 steps become 2.3 million).

## The order of the work

1. Build the 18-digit parts of a law, and confirm that the stall is gone.
2. Bring the walls into the stepper.
3. Make it fast: changed laws only, and a faster division.
4. Retire the rate kernel with its five guards.

The owner asked for steps 1 and 3 on 2026-11-27. Steps 2 and 4 wait.

## The checks for each step

- Each of the 280 tests passes, also with the sanitizers. A fresh build directory for each check.
- The 35 cases and the hunt inputs, with the group step on and off: end values, steps, and stocks below zero.
- The run time of the plant for 10 h, with the group step on and off.

## Results

Nothing yet.
