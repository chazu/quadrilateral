#!/bin/sh
set -eu
quad=$1
dir=tests/data/observe
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
"$quad" explain "$dir/acceptance.quad" >"$d/ir"
grep -q '^scheduled input span tick=2 cell=meter.x %span \[3,5\]' "$d/ir"
grep -q '^scheduled switch narrow tick=2 owner=store model=small' "$d/ir"
for mode in normal laws checked; do
    case $mode in
        normal) set -- ;;
        laws) set -- --laws ;;
        checked) set -- --check-kernels ;;
    esac
    "$quad" run "$dir/acceptance.quad" --commit "$dir/acceptance.trace" --verify "$@" >"$d/$mode"
    cmp "$d/normal" "$d/$mode"
done
grep -q '^+ observation=active small lifetime=1' "$d/normal"
grep -q '^+ observation=port store.wide.view lifetime=1' "$d/normal"
grep -q '^+ observation=contact tentative excluded .*end=2 safe=2' "$d/normal"
grep -q '^+ observation=threshold unknown lifetime=1' "$d/normal"
grep -q '^refused=contradiction revision=2 tick=1' "$d/normal"
grep -q '^revisions=9 tick=9 journal=12 refused=1 verified=yes' "$d/normal"
bad_schedule() {
    sed "$1" "$dir/acceptance.quad" >"$d/bad.quad"
    if "$quad" check "$d/bad.quad" >"$d/error" 2>&1; then exit 1; fi
    grep -q "$2" "$d/error"
}
bad_schedule 's/at:4,path/at:2,path/' 'same cell or owner'
bad_schedule 's/path:"meter.x"/path:"meter.y"/' 'typed base input'
bad_schedule 's/value:%span \& 6mm/value:%time \& 1s/' 'typed base input'
bad_schedule 's/owner:"store",model:"small"/owner:"store",model:"absent"/' 'typed base input'
echo 'Integration: scheduled switches, quantity evidence, refusal, correction and restore agree'
