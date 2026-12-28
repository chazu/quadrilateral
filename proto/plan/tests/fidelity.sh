#!/bin/sh
set -eu
exe=$1
dir=proto/plan/examples
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
src=$dir/fidelity.quad
"$exe" explain "$src" >"$d/log"
for reason in hidden-dependency persistent-under-switching missing-invariant; do
    grep -q "status=$reason" "$d/log"
done
grep -q 'coarse .*eligible depth=3' "$d/log"
for mode in auto continuous incremental composed; do
    "$exe" run "$src" "$dir/fidelity.trace" --verify --policy "$mode" >"$d/log"
    grep '^[+-]' "$d/log" >"$d/$mode"
    cmp "$d/auto" "$d/$mode"
done
sed 's/history:3/history:2/' "$src" >"$d/small"
"$exe" explain "$d/small" | grep -q 'coarse .*insufficient-history depth=3'
"$exe" run "$d/small" "$dir/fidelity.trace" --verify >"$d/log"
test "$(grep -c 'representation=fine ' "$d/log")" = 15
sed 's/field:"identity"/field:"cycle"/' "$src" >"$d/lie"
if "$exe" explain "$d/lie" >"$d/log" 2>&1; then exit 1; fi
grep -q 'invariant changes' "$d/log"
sed 's/phase tag c/phase tag ghost/' "$src" >"$d/typo"
if "$exe" explain "$d/typo" >"$d/log" 2>&1; then exit 1; fi
grep -q 'expected register names' "$d/log"
sed 's/initial:false/initial:bool/' "$src" >"$d/unknown"
"$exe" explain "$d/unknown" | grep -q 'fidelity fallback=joint'
"$exe" run "$d/unknown" "$dir/fidelity.trace" --verify --quiet | grep -q 'verified=yes'
"$exe" explain "$dir/regimes.quad" | grep -q 'absent .*persistent-under-switching'
printf 'step 0\nstep 1\nstep 0\nstep 1\nwatch all\n' | "$exe" run "$dir/regimes.quad" --verify | grep -q 'signal=1'
for u in true false; do
    sed "s/unit: #Route/unit: #Route \& {u:$u}/; /^mode:/d" "$dir/regimes.quad" >"$d/fixed"
    "$exe" explain "$d/fixed" | grep -q 'absent .*eligible depth=2'
done
printf 'step 0\nstep 1\nstep 0\nwatch all\n' | "$exe" run "$src" --decisions --verify | grep -q 'map_work=1080 '
echo 'Fidelity: field changes, budget, invariant, joint fallback and unsafe schedules passed'
