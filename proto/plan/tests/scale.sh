#!/bin/sh
set -eu
exe=$1
p=proto/plan/examples
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
cat >"$d/cases" <<'TRACE'
watch 0 1
step 0 0=1 1=1
step 0 1=1 2=1
step 1 0=0 2=0
watch all
step 0
TRACE
"$exe" scale "$p/shift.quad" "$d/cases" --workers 3 --budget-us 1 --budget-bytes 1 >"$d/out"
grep -q 'steps=4 patches=6 blocks=3 changed_inputs=2046 ' "$d/out"
awk -F, 'NR>2 {
    if (NF!=20 || $6>$7 || $7>$8 || $8>$9 || $10<$11 || $12>$13 || $18!=6) exit 1
    if (NR==3) n=$19
    if ($19!=n) exit 1
    if ($1=="auto" && $14>0) promoted++
} END { if (NR!=12 || !promoted) exit 1 }' "$d/out"
"$exe" scale "$p/rules.quad" "$p/rules.trace" --workers 2 >"$d/out"
awk -F, 'NR>2 { if (NR==3) n=$20; if ($20!=n || !n) exit 1 }' "$d/out"
if "$exe" scale "$p/checked.quad" </dev/null >"$d/out" 2>&1; then exit 1; fi
grep -q 'nonempty workload' "$d/out"
printf 'step 1:0\n' >"$d/invalid"
if "$exe" scale "$p/checked.quad" "$d/invalid" >"$d/out" 2>&1; then exit 1; fi
grep -q 'reading contradicts' "$d/out"
echo 'Scale: work, locality, promotion, latency, storage budgets and verification passed'
