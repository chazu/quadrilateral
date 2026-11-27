# An experiment with the limits of the scale of an inner value

Status: a throwaway experiment for ADR 0028, on branch `implicit-lab`. It is not a part of the runtime.

The patch applies to commit 74e28f5 and to the commits before it. Later commits have the 18-digit parts of ADR 0028, and the limits that the patch changes are gone.

`limits.patch` changes `inner_scale` in `src/front/elab.c`. The three limits of ADR 0018 section 3 then come from the environment:

- `QUAD_PFINEST`: the finest scale of an inner product. The default is -12.
- `QUAD_QFINEST`: the finest scale of an inner quotient. The default is -12.
- `QUAD_QDIGITS`: the decimals that an inner quotient has more than the default of its dimension. The default is 6.

With no variable set, the compiler gives the same IR as before, and each of the 280 tests passes.

## How to run

    git apply proto/scale/limits.patch
    make BUILD=build/scale
    QUAD_PFINEST=-18 QUAD_QFINEST=-18 build/scale/quad run FILE --group --until 300s --show tank.volume

Do not commit the patched file. The experiment is not the decision of ADR 0028: a fixed limit cannot serve each content.

## The inputs

The inputs are in `tests/data/boundary` of the main checkout, which is not in git yet: `hunt5/sat18.quad`, `hunt5/sat-16.quad`, `hunt5/lin18.quad`, `gain/multi3.quad`, `gain/quadleak.quad`, `noise/dose.quad`, `noise/through-slow.quad`, `noise/thermowall-20000.quad`, `stock/cascade2.quad`.

ADR 0028 has the results.
