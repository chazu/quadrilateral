# Regression cases

These cases check that a change of the runtime keeps the results of whole runs. The unit tests are in `tests/*.c`.

    tests/regress/run.sh                 # build in build/regress, run, compare
    tests/regress/run.sh build/x         # the same in another build directory
    tests/regress/run.sh build/x --update   # write the expected files

Each case runs twice: with the rate kernel, and with the group step (ADR 0027). A line of the output has the end values, the count of the steps (`boundaries`), each stock that was below zero at a step, and the hash of the world.

- `runner.c`: the program that runs one case.
- `in/`: the inputs. They come from the checks of 2026-11-24 to 2026-11-27. The examples in `examples/` are cases also: the plant, and the four examples in other domains (`predators`, `reactor`, `satellite`, `tribe`).
- `expected-kernel.txt`, `expected-group.txt`: the expected lines.

A change that is only faster must give no difference. A change of a result needs a reason, and then `--update` writes the new lines in the same commit.

The runner knows the standard kernels of `kernels/` (ADR 0029). The cases with `-heat` in their names, and `heat-rooms`, have types that name a kernel operation. The kernel `heat` carries its library (`kernels/heat.quad`), so no case names a library file. `QUAD_LAWS=1` in the environment runs each such law with no kernel, and `QUAD_CHECK=1` compares each kernel operation with its law. With `QUAD_LAWS=1` these cases give the same lines.

The case `block-down` has a law in an `if` block (ADR 0031), and the satellite has one also. The satellite and the reactor use `math.Clamp` and `math.Min` on fields. Such content always has the group step, so the two files have the same line for these three cases.

Five cases have a stock below zero by design: their stocks have a sign (`dhd-charge`, `dhd-osc`, `dhd-minus1`, `dhd-sc18`, and the place in the orbit of `satellite`).

A run takes about 40 s.
