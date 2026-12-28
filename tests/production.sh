#!/bin/sh
set -eu
quad=$1
dir=tests/data/observe
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
"$quad" check "$dir/basic.quad" >/dev/null
"$quad" ir "$dir/basic.quad" | grep -q '^observe signal: bool flag.active -> flag.active$'
"$quad" run "$dir/basic.quad" >"$d/view"
printf 'opposite  unknown\nsignal  unknown\n' | cmp - "$d/view"
"$quad" run "$dir/basic.quad" --observe signal --until 2s --every 1s \
    --set flag.active=true@1s --set flag.active=false@2s >"$d/table"
awk 'NR>1 {print $NF}' "$d/table" >"$d/values"
printf 'unknown\ntrue\nfalse\n' | cmp - "$d/values"
if "$quad" run "$dir/basic.quad" --observe missing >"$d/out" 2>&1; then exit 1; fi
grep -q 'invalid observation' "$d/out"
echo 'Production CLI: observation checks passed'
