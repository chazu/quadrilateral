#!/bin/sh
set -eu
quad=$1
client=$2
p=examples/observation-history
dir=tests/data/observe
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
"$client" >"$d/client"
cat >"$d/expected" <<'VIEW'
revision=1 time=0 answers=1 revised=0
revision=2 time=2 answers=3 revised=0
revision=3 time=5 answers=a revised=0
revision=4 time=5 answers=8 revised=2
VIEW
cmp "$d/client" "$d/expected"
"$quad" run "$p.quad" --trace "$p.trace" --verify >"$d/default"
"$quad" run "$p.quad" --trace "$p.trace" --verify --policy incremental >"$d/incremental"
cmp "$d/default" "$d/incremental"
grep -q '^@1 .*policy=incremental' "$d/default"
grep -q '^@4 .*tick=5 .*reason=correction' "$d/default"
grep -q '^revise step=1 tick=2 lane=0 remove=1 add=0' "$d/default"
grep -q '^revise step=2 tick=5 lane=0 remove=2 add=0' "$d/default"
grep -q 'reason=restart lineage=2' "$d/default"
"$quad" run "$p.quad" --trace "$p.trace" --policy continuous --verify >"$d/control"
for mode in default control; do
    grep -E '^(@|[+-] lane=|revise |refused)' "$d/$mode" | sed 's/ work=.*//' >"$d/$mode.out"
done
cmp "$d/default.out" "$d/control.out"
"$quad" run "$dir/fidelity.quad" --trace "$dir/fidelity.trace" --verify >"$d/fixed"
if grep -q '^model=' "$d/fixed"; then exit 1; fi
if "$quad" run "$p.quad" --trace "$p.trace" --policy deferred >"$d/bad" 2>&1; then exit 1; fi
grep -q 'sufficient certificate, history and reserve' "$d/bad"
if "$quad" run "$dir/clock.quad" --trace "$dir/clock.trace" --policy auto >"$d/bad" 2>&1; then exit 1; fi
grep -q 'world scheduler' "$d/bad"
if "$quad" run "$p.quad" --trace "$p.trace" --promotion-budget 7 >"$d/bad" 2>&1; then exit 1; fi
grep -q 'explicit replay' "$d/bad"
echo 'Defaults: C and CLI history example, explicit control and policy refusals passed'
printf 'p:#Phenomenon\n\000bad\n' >"$d/nul.quad"
if "$quad" check "$d/nul.quad" >"$d/error" 2>&1; then exit 1; fi
grep -q 'as source text' "$d/error"
