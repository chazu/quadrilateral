#!/bin/sh
set -eu
exe=$1
p=proto/plan/examples
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
cat >"$d/cross" <<'EOF1'
watch 0 63
step 0 0=1 63=2
step 0 0=2 63=1
fields x
fields *
step 0
watch all
step 3
watch none
EOF1
"$exe" run "$p/rules.quad" "$d/cross" --verify --workers 3 >"$d/out"
grep -q '^rule=paths a->c delta=+1$' "$d/out"
grep -q '^rule=paths a->c delta=+4096$' "$d/out"
for pair in 'shift switch' 'correlation correlation' 'rotation rotation' 'coupled coupled' 'fidelity fidelity' 'rules rules'; do
    set -- $pair
    "$exe" run "$p/$1.quad" "$p/$2.trace" --policy continuous --verify >"$d/base"
    grep -E '^(@|[+-] lane=|rule=)' "$d/base" | sed 's/ policy=.*//' >"$d/expected"
    for mode in auto composed incremental; do
        for n in 2 3 4; do
            "$exe" run "$p/$1.quad" "$p/$2.trace" --workers "$n" --policy "$mode" --verify >"$d/out"
            grep -E '^(@|[+-] lane=|rule=)' "$d/out" | sed 's/ policy=.*//' >"$d/actual"
            cmp "$d/actual" "$d/expected"
        done
    done
done
if "$exe" run "$p/regimes.quad" --workers 3 </dev/null >"$d/out" 2>&1; then exit 1; fi
grep -q 'cannot partition' "$d/out"
if "$exe" run "$p/clock.quad" --workers 2 </dev/null >"$d/out" 2>&1; then exit 1; fi
grep -q 'requires one worker' "$d/out"
echo 'Parallel: signed order, cross-partition joins, feedback, fidelity and refusal checks passed'
