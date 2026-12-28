#!/bin/sh
set -eu
exe=$1
p=proto/plan/examples
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT

# Use the same port graph with a projection, a join and a temporal pipe.
sed -e 's/lanes: 4096/lanes: 131/' -e '/^b: #Register/s/initial:true/initial:false/' \
    -e '/^d: #Register/s/initial:false/initial:true/' "$p/coupled.quad" >"$d/law"
cat >>"$d/law" <<'QUAD'
fine: #Representation & {keep:"*",cost:4}
compact: #Representation & {keep:"a b c",cost:3}
hidden: #Representation & {keep:"c",cost:1}
ab: #Fact & {field:"current",row:{source:"a",target:"b"}}
bc: #Fact & {field:"latched",row:{source:"b",target:"c"}}
paths: #Rule & {body:#Follow,timing:"once",support:"count"}
reach: #Rule & {body:#Follow,timing:"closure",support:"presence"}
previous: #Pipe & {from:"reach",body:#Follow,timing:"next",support:"presence"}
QUAD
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
"$exe" explain "$d/law" >"$d/out"
grep -q 'compact .*eligible depth=2 fields= latched' "$d/out"
grep -q 'hidden .*hidden-dependency' "$d/out"
for policy in continuous incremental composed auto; do
    for n in 1 3 4; do
        "$exe" run "$d/law" "$d/input" --policy "$policy" --workers "$n" --verify >"$d/out"
        grep -E '^(@|[+-] lane=|rule=)' "$d/out" | sed 's/ policy=.*//' >"$d/result"
        if [ "$policy" = continuous ] && [ "$n" = 1 ]; then cp "$d/result" "$d/control"; fi
        cmp "$d/control" "$d/result"
        if [ "$policy" = auto ] && [ "$n" = 1 ]; then
            grep -q 'representation=compact from=fine' "$d/out"
            grep -q 'representation=fine from=compact' "$d/out"
        fi
    done
done
awk '/^@/ {revision=$1} /^rule=paths a->c/ {print revision,$0}' "$d/control" >"$d/counts"
grep -qx '@3 rule=paths a->c delta=+15' "$d/counts"
grep -qx '@4 rule=paths a->c delta=-15' "$d/counts"
grep -qx '@5 rule=paths a->c delta=+15' "$d/counts"
grep -qx '@6 rule=paths a->c delta=-15' "$d/counts"
grep -qx '@8 rule=paths a->c delta=+15' "$d/counts"
grep -qx '@13 rule=paths a->c delta=+17161' "$d/counts"
awk '/^@/ {revision=$1} /^rule=previous/ {print revision,$0}' "$d/control" >"$d/delayed"
grep -qx '@2 rule=previous a->b delta=+1' "$d/delayed"
grep -qx '@3 rule=previous a->c delta=+1' "$d/delayed"
if grep -Eq '^@(4|5|6) ' "$d/delayed"; then exit 1; fi
grep -qx '@7 rule=previous a->c delta=-1' "$d/delayed"
test "$(grep -c '^@' "$d/control")" = 205
echo 'Combined: 2460 revisions of typed ports, hidden state, cross-partition joins and temporal support passed'
