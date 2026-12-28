#!/bin/sh
set -eu
exe=$1
p=proto/plan/examples/symbolic
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
refuse() {
    if "$exe" "$@" >"$d/log" 2>"$d/err"; then exit 1; fi
    grep -q 'refused' "$d/err"
}

"$exe" explain "$p/chain.quad" | grep -q 'blind=never target=16 full=31'
"$exe" run "$p/chain.quad" "$p/chain.trace" --verify >"$d/log"
grep -q 'tick=31 free=0 target=1 state=1718048085' "$d/log"
printf 'step ?:?\nread 1\nread 0\n' >"$d/input"
refuse run "$p/chain.quad" "$d/input" --verify
grep -q 'inconsistent affine evidence' "$d/err"
awk 'BEGIN { for (t=0;t<128;t++) print "step " (t%3 ? "0":"?") ":" (t%5 ? "0":"?") }' >"$d/partial"
"$exe" run "$p/chain.quad" "$d/partial" --verify --quiet >"$d/log"
"$exe" run "$p/bounds.quad" "$p/bounds.trace" --verify >"$d/log"
grep -q 'fine 0.25 -> 0.5' "$d/log"
grep -q '^@3 reads=2 changed=1' "$d/log"
"$exe" run "$p/length.quad" "$p/length.trace" --verify >"$d/log"
grep -q 'fine absent -> 0.0005 .. 0.0015' "$d/log"
printf 'set item.x %%count 1 3\n' >"$d/input"
refuse run "$p/length.quad" "$d/input"

for mode in continuous incremental deferred auto; do
    "$exe" run "$p/ring.quad" "$p/ring.trace" --verify --policy "$mode" >"$d/log"
    sed -e 's/ policy=[^ ]*//' -e '/^revisions=/d' "$d/log" >"$d/$mode"
    cmp "$d/continuous" "$d/$mode"
done
sed 's/history:11/history:10/' "$p/ring.quad" >"$d/short"
refuse run "$d/short" "$p/ring.trace" --policy deferred
"$exe" run "$d/short" "$p/ring.trace" --verify --quiet | grep -q 'work=69632 '
# Recovery after repeated changes between point, full and aggregate demand.
awk 'BEGIN { for(t=0;t<128;t++) {
    if(t%13==0) print "watch all"
    else if(t%5==0) print "watch total"
    else if(t%3==0) print "watch none"
    else print "watch " t%3
    print "step " int(t/9) " " int(t/16)
}}' >"$d/mixed"
for gain in 1 2 8 16; do
    sed -e "s/gain:8/gain:$gain/" -e 's/history:11/history:32/' -e 's/sites:4096/sites:47/' "$p/ring.quad" >"$d/test"
    for mode in auto incremental; do
        "$exe" run "$d/test" "$d/mixed" --verify --quiet | grep -q 'tick=128'
    done
done
cat >"$d/alternating" <<'END'
#Tap: {offset:%count, value:%count}
#Word32: {next:%count,drive:%count}
#Single: #Word32 & {
    here:#Tap & {offset:0}
    x:.here.value
    law:.next == 2*.x + .drive*(.x*.x*.x + .x + 1)
}
s: #Single
run: #WordPlan & {law:"s",sites:17,history:63,seed:1}
END
"$exe" explain "$d/alternating" | grep -q 'bound=63 budget=63 replay=eligible'
"$exe" run "$d/alternating" "$d/mixed" --verify --quiet | grep -q 'tick=128'
sed 's/2\*\.x + .drive\*(.x\*.x\*.x + .x + 1)/.x + .drive/' "$d/alternating" >"$d/persistent"
"$exe" explain "$d/persistent" | grep -q 'proof=persistent'
sed 's/gain:8/gain:1/' "$p/ring.quad" >"$d/unknown"
"$exe" explain "$d/unknown" | grep -q 'proof=unknown'
echo 'Symbolic: affine elimination, exact ring replay, capacity and typed interval checks passed'

"$exe" run proto/plan/examples/clock.quad proto/plan/examples/clock.trace --verify >"$d/log"
grep -q 'retract prediction=1' "$d/log"
grep -q 'warning possible first=\[22/3,26/3\]' "$d/log"
grep -q 'limit forced first=\[26/3,36/3\]' "$d/log"
printf 'predict 20\ninput 4 3\nadvance 1 4\n' >"$d/stale"
refuse run proto/plan/examples/clock.quad "$d/stale" --verify
grep -q 'stale or unsafe' "$d/err"
printf 'predict 20\nadvance 18446744073709551617 1\n' >"$d/overflow"
refuse run proto/plan/examples/clock.quad "$d/overflow"
echo 'Time: conditional windows, retraction, interruption and revision checks passed'

# The dependency cone crosses the same physical site more than once
# on a short ring. Verify both closed and scanned totals after rollover.
awk 'BEGIN {
    for(t=0;t<96;t++) {
        if (t%17==0) print "watch all"
        else if (t%11==0) print "watch none"
        else if (t%5==0) print "watch total"
        else print "watch " (t%3)
        if (t%32<16) print "step 4294967295 4294967295"
        else print "step " t " " (t*79)
    }
}' >"$d/rollover"
for sites in 3 4 5 19; do
    for body in '2*.x.value*(1+.l.value-.r.value)+.drive' '4*.l.value*.r.value+.drive' '8*.r.value+.drive+5'; do
        sed -e 's/offset:-1/offset:-2/' -e 's/offset:1/offset:2/' \
            -e "s/\.next == .*/.next == $body/" -e "s/sites:4096/sites:$sites/" \
            -e 's/seed:31/seed:4294967295/' -e 's/history:11/history:64/' "$p/ring.quad" >"$d/small"
        for mode in continuous incremental deferred auto; do
            "$exe" run "$d/small" "$d/rollover" --verify --policy "$mode" >"$d/log"
            sed -e 's/ policy=[^ ]*//' -e '/^revisions=/d' "$d/log" >"$d/$mode"
            cmp "$d/continuous" "$d/$mode"
        done
    done
done
echo 'Polynomial: 9216 wraparound revisions matched the source equations across four methods'
