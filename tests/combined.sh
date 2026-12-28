#!/bin/sh
set -eu
quad=$1
law=tests/data/observe/combined.quad
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
cat >"$d/input" <<'TRACE'
watch 0 31 65 97 130
step 0
step 1 0=0 130=0
fields latched
fields *
fields latched
step 1 0=0 130=0
fields *
watch none
step 2
step 0
watch all
step 1
TRACE
awk 'BEGIN {
    for(i=0;i<128;i++) {
        if (i%8==0) print "fields latched"
        if (i%8==3) print "fields *"
        if (i%8==6) print "watch 0 31 65 97 130"
        if (i%8==7) print "watch all"
        printf "step %d",i%8
        for(j=i%3;j<131;j+=3) printf " %d=%d",j,(i+j+1)%8
        print ""
    }
}' >>"$d/input"
"$quad" explain "$law" >"$d/plans"
grep -q 'representation compact .*depth=2 preserves latched' "$d/plans"
grep -q 'representation hidden .*refused: hidden causal dependency' "$d/plans"
for mode in continuous incremental composed auto deferred fidelity; do
    for n in 1 3 4; do
        "$quad" run "$law" --trace "$d/input" --verify --policy "$mode" --workers "$n" >"$d/out"
        grep -q '^revisions=205 .*verified=yes' "$d/out"
        grep -q "^workers=$n partitions=$n " "$d/out"
        grep -E '^(@|[+-] lane=|relation=)' "$d/out" | sed 's/ work=.*//' >"$d/results"
        if [ "$mode" = continuous ] && [ "$n" = 1 ]; then cp "$d/results" "$d/reference"; fi
        cmp "$d/reference" "$d/results"
        if [ "$mode" = auto ]; then
            grep -q '^model=compact from=fine' "$d/out"
            grep -q '^model=fine from=compact' "$d/out"
            if grep -q '^model=hidden' "$d/out"; then exit 1; fi
        fi
    done
done
awk '/^@/ {id=$1} /^relation=(paths|previous) source=a target=c/ {print id,$0}' "$d/reference" >"$d/counts"
for entry in 3:+15 4:-15 5:+15 6:-15 8:+15 13:+17161; do
    revision=$(printf '%s' "$entry" | cut -d: -f1)
    amount=$(printf '%s' "$entry" | cut -d: -f2)
    grep -qx "@$revision relation=paths source=a target=c delta=$amount" "$d/counts"
done
grep -qx '@3 relation=previous source=a target=c delta=+1' "$d/counts"
grep -qx '@7 relation=previous source=a target=c delta=-1' "$d/counts"
if grep -Eq '^@(4|5|6) relation=previous' "$d/counts"; then exit 1; fi

# An explicit invalid request must preserve the compact model and all
# delayed supports. The next valid command still matches the control.
sed '4a\
try switch hidden
' "$d/input" >"$d/invalid"
"$quad" run "$law" --trace "$d/invalid" --policy auto --workers 4 --verify >"$d/out"
grep -q '^refused line=5 revision=4' "$d/out"
grep -E '^(@|[+-] lane=|relation=)' "$d/out" | sed 's/ work=.*//' | cmp "$d/reference" -
echo 'Combined: 2460 original revisions and 1230 additional fixed-policy revisions matched'
