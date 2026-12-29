#!/bin/sh
# Check the worked examples in docs/village.md.
set -eu
quad=$1
village=$2
model=examples/village/supper.quad
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT

# Run two shifts by hand, then spend a log twice in the rain.
puddlewick_shifts() {
    "$quad" run "$model" --until 2s --every 1s \
        --set fig.gather=1@0s --set peg.chop=1@0s \
        --set fig.gather=0@1s --set peg.chop=0@1s \
        --set fig.stew=1@1s --set peg.build=1@1s "$@"
}
stocks=fig.baskets,peg.logs,fig.meals,peg.benches
puddlewick_shifts --show "$stocks" >"$d/manual"
awk 'NR>1 {$1=$1; print}' "$d/manual" >"$d/stock"
printf '0 0 0 0 0\n1 1 2 0 0\n2 0 0 4 1\n' | cmp - "$d/stock"
puddlewick_shifts --set peg.rain=1@0s --show "$stocks" >"$d/rainy"
awk 'NR>1 {$1=$1; print}' "$d/rainy" >"$d/stock"
printf '0 0 0 0 0\n1 1 1 0 0\n2 0 -1 4 1\n' | cmp - "$d/stock"
puddlewick_shifts --changes --observe logs | grep '^[+-]' >"$d/changes"
cat <<'END' | cmp - "$d/changes"
+ logs [0,0] %wood
- logs [0,0] %wood
+ logs [2,2] %wood
- logs [2,2] %wood
+ logs [0,0] %wood
END

# The number of trial shifts must not change the weather.
for depth in 1 2 3 4 5 6; do
    "$village" --seed 7 --depth "$depth" --explain >"$d/seed"
    "$village" --weather RDDRDR --depth "$depth" --explain >"$d/tape"
    cmp "$d/seed" "$d/tape"
    "$village" --weather DDDDDD --depth "$depth" --explain >"$d/dry"
    awk '/^Trial/ {trials=$3} /^Supper/ {print trials,$3}' "$d/dry" >>"$d/depths"
    cat "$d/seed" "$d/dry" >>"$d/days"
done
printf '18 6\n104 9\n333 8\n1607 9\n4831 9\n10754 9\n' | cmp - "$d/depths"

# Reconstruct all four stocks independently. A job cannot spend a new log.
awk '
    /^shift/ { t=baskets=logs=meals=benches=0; next }
    /^[ ]*[1-6] / {
        stew=($3=="stew"); build=($4=="build")
        if ($1!=++t || stew>baskets || stew+build>logs) exit 1
        baskets+=($3=="gather")-stew
        logs+=($4=="chop")*(1+($2=="dry"))-stew-build
        meals+=($3=="pickle")+4*stew
        benches+=build
        guests=(meals<3*benches ? meals : 3*benches)
        if ($5!=baskets || $6!=logs || $7!=meals || $8!=benches || $9!=guests) exit 1
    }
    /^Supper/ { if (t!=6 || $3!=guests) exit 1; days++ }
    END { if (days!=12) exit 1 }
' "$d/days"

# The next weather report cannot affect an earlier plan.
"$village" --seed 7 --explain >"$d/rain"
"$village" --weather RDDDDR --explain >"$d/clear"
head -n 7 "$d/rain" >"$d/prefix"
head -n 7 "$d/clear" | cmp - "$d/prefix"
grep -qx '  plan pickle/build pickle/build  guests=7 total=16' "$d/rain"
grep -Fqx 'Supper for 7 of 9.' "$d/rain"
grep -Fqx 'Supper for 9 of 9.' "$d/clear"
"$village" --seed 2 >"$d/other"
"$village" --weather RDDDRD | cmp - "$d/other"

# Two plans leave the same supplies after shift four if the villagers
# follow them. A different tie break changes which job they do first.
sed 's/prefersGathering: false/prefersGathering: true/' "$model" >"$d/woods.quad"
"$quad" run "$d/woods.quad" --observe preference | grep -q '^preference  *true$'
"$village" --weather DDDDDD --depth 3 --explain >"$d/cellar"
grep -Fqx '  plan pickle/build gather/chop stew/build  guests=6 total=12' "$d/cellar"
"$village" --weather DDDDDD --depth 3 --model "$d/woods.quad" --explain >"$d/woods"
grep -Fqx '  plan gather/build stew/chop pickle/build  guests=6 total=12' "$d/woods"
grep -Fqx 'Supper for 9 of 9.' "$d/woods"
VILLAGE="$village" sh examples/village/survey.sh 3 "$d/woods.quad" >"$d/forest"
awk '$1=="9" {print $2,$3}' "$d/forest" | grep -qx '44 648'
sed '/prefersGathering: false/d' "$model" >"$d/unknown.quad"
if "$village" --model "$d/unknown.quad" >"$d/error" 2>&1; then exit 1; fi
grep -Fq 'Set fig.prefersGathering to true or false.' "$d/error"

# Try two larger pots and test the minimum reserve on every weather pattern.
for size in 5 6; do
    sed "s/4meal\\/basket/${size}meal\\/basket/" "$model" >"$d/pot.quad"
    "$village" --seed 7 --model "$d/pot.quad" | grep -Fqx "Supper for $((size + 3)) of 9."
done
for reserve in 0 1 2; do
    sed "s/logs: 0log/logs: ${reserve}log/" "$model" >"$d/pile.quad"
    VILLAGE="$village" sh examples/village/survey.sh 2 "$d/pile.quad" >"$d/survey"
    awk '$1=="9" {print $2,$3}' "$d/survey" >>"$d/full"
done
printf '32 540\n56 702\n64 729\n' | cmp - "$d/full"

reject() {
    if "$village" "$@" >"$d/error" 2>&1; then exit 1; fi
    grep -q '^Usage: village' "$d/error"
}
reject --seed -1
reject --seed 18446744073709551616
reject --depth 0
reject --depth 7
reject --weather DR
reject --weather DRDDXD
reject --seed 7 --weather DDDDDD
echo 'Puddlewick: jobs, weather, planning, preferences, pot sizes and wood reserves passed'
