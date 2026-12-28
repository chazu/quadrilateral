# Whole-world regression checks

Run the script from the repository root. It builds a runner and compares its output with the tracked results.
Each run exercises 70 cases with the rate kernel and the same 70 with the [group stepper](../../docs/adr/0027-the-host-steps-a-group-of-stocks.md).

```sh
bash tests/regress/run.sh build
QUAD_CHECK=1 bash tests/regress/run.sh build
QUAD_LAWS=1 bash tests/regress/run.sh build
```

The optional directory argument defaults to `build/regress`.
Set `TMO` to change the per-case timeout from 120 seconds on systems with `timeout` or `gtimeout`.

| Mode | Evaluation |
| --- | --- |
| Default | Use the standard kernels and declared operations. |
| `QUAD_CHECK=1` | Compare operations against the source laws, as with `quad run --check-kernels`. |
| `QUAD_LAWS=1` | Use the source laws in place of library operations, as with `quad run --laws`. |

The `-heat` cases and `heat-rooms` exercise the library operations in [ADR 0029](../../docs/adr/0029-a-library-law-names-a-kernel-operation.md).
See [the production suite](../../docs/build.md#choose-a-test-scope) for observation delivery, model changes, corrections, worker isolation and CLI compatibility.

## Read a result

The [runner](runner.c) compiles [test inputs](in/) and [examples](../../examples/).
It reports final values, sampled minima and maxima, the number of simulation boundaries, negative stock minima and the world hash.
Five cases use signed stocks by design. They are `dhd-charge`, `dhd-osc`, `dhd-minus1`, `dhd-sc18` and the position in `satellite`.

With `build` as the directory, inspect `build/regress-kernel.txt` and `build/regress-group.txt`.
The matching `.diff` files show differences from [the kernel results](expected-kernel.txt) and [the group results](expected-group.txt).

## Repeat one case

After the script builds the runner in `build`, run a single program directly.

```sh
build/regress-runner examples/tank.quad --until 1200 --every 120 \
    --from 600 --show tank.volume,tank.outflow
```

The runner takes times in seconds. `--from` sets the start of the range statistics.
Use `--set CELL=VALUE@SECONDS` for an input and `QUAD_GROUP=1` to select the group stepper.
The [production CLI](../../docs/cli.md#query-a-finite-relation) uses `--from` for a predecessor state in a joint query.

## Maintain the reference files

A performance optimization must preserve the expected results.
For an intentional change in behavior, inspect both diffs and explain the numerical or semantic reason.
The command `bash tests/regress/run.sh build --update` overwrites both tracked reference files.
Commit those files with the change that justifies the results.
