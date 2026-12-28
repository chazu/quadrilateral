#!/bin/sh
set -eu
exe=$1
dir=proto/plan/examples
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"$exe" explain "$dir/coupled.quad" >"$tmp/plan"
grep -q 'composition=3 groups history=2' "$tmp/plan"
test "$(grep -c 'from group 0: 2 message classes' "$tmp/plan")" = 2
"$exe" explain "$dir/feedback.quad" >"$tmp/plan"
grep -q 'composition=1 groups' "$tmp/plan"
grep -q 'group 0: first second' "$tmp/plan"
"$exe" explain "$dir/correlation.quad" | grep -q 'composition=joint (a shared branch'
"$exe" run "$dir/coupled.quad" "$dir/coupled.trace" --policy composed --verify --decisions >"$tmp/decisions"
grep -q 'incremental=1 deferred=1' "$tmp/decisions"
grep -q 'incremental=2 deferred=1' "$tmp/decisions"
for case in coupled feedback correlation; do
    case $case in
    feedback) printf 'watch 1\nstep 0\nstep 0\n' >"$tmp/trace" ;;
    *) cp "$dir/$case.trace" "$tmp/trace" ;;
    esac
    for p in continuous composed; do
        "$exe" run "$dir/$case.quad" "$tmp/trace" --policy "$p" --verify >"$tmp/raw"
        sed -e 's/ policy=.*//' -e '/^  groups/d' -e '/revisions=/d' "$tmp/raw" >"$tmp/$p"
    done
    cmp "$tmp/continuous" "$tmp/composed"
done
echo "Components: exact port classes, mixed work, cyclic group and joint fallback passed"
