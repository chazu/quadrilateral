#!/bin/sh
set -eu
quad=$1
bench=$2
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
"$bench" --source >"$d/workload"
"$quad" check "$d/workload" >/dev/null
for method in changes scan; do
    "$quad" run "$d/workload" "--$method" --until 3 --every 1 \
        --set p0000.x=true@1 --set p0007.x=true@2 >"$d/$method.out"
    sed 's/ reads=.*//' "$d/$method.out" >"$d/$method"
done
cmp "$d/changes" "$d/scan"
grep -q '^@3 .*reads=1 ' "$d/changes.out"
grep -q '^@3 .*reads=8 ' "$d/scan.out"
if "$bench" --damage >"$d/invalid" 2>&1; then exit 1; fi
grep -q 'v->truth' "$d/invalid"
echo 'Serial: prebound scans, ordered deltas and bad-output detection passed'
