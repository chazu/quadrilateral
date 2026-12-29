#!/bin/sh
# Check the predictions in docs/getting-started.md with the production CLI.
set -eu
quad=$1
fair=examples/fair
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT

"$quad" run "$fair/snails.quad" --show pip.duration,bolt.speed,mist.duration >"$d/race"
awk '{$1=$1; print}' "$d/race" >"$d/results"
printf 'pip.duration 60 s\nbolt.speed 0.03 m s^-1\nmist.duration 30 .. 60 s\n' | cmp - "$d/results"
sed 's/duration: 40s/duration: 40s, speed: 2cm\/s/' "$fair/snails.quad" >"$d/conflict.quad"
if "$quad" check "$d/conflict.quad" >"$d/error" 2>&1; then exit 1; fi
grep -q 'bolt.travel' "$d/error"
sed 's/<=4cm\/s/<=6cm\/s/' "$fair/snails.quad" >"$d/rematch.quad"
"$quad" run "$d/rematch.quad" --show mist.duration | grep -q '20 \.\. 60 s$'

# The outage leaves ten seconds to move the last forty scoops.
for rate in 2 4; do
    "$quad" run "$fair/slime.quad" "$fair/judge.quad" --until 40s --every 10s \
        --set pump.speed=0@10s --set pump.speed="$rate"@20s --set pump.speed=0@30s \
        --show barrel.amount,tank.amount --observe ready >"$d/outage"
    awk -v rate="$rate" '
        NR==1 {next}
        $2+$3!=120 {exit 1}
        $1==10 || $1==20 {if ($3!=20) exit 1}
        $1>=30 {if ($3!=20+rate*10 || $4!=(rate==4 ? "true" : "false")) exit 1}
        END {if (NR!=6) exit 1}
    ' "$d/outage"
done

# Check every sample, including the two endpoints of the finish window.
check_duck() {
    "$quad" run "$fair/slime.quad" "$fair/duck.quad" "$fair/judge.quad" \
        --until 40s --every 1s --set pump.speed="$1"@0s --set pump.speed="$2"@"$3"s \
        --show barrel.amount,tank.amount --observe ready >"$d/levels"
    awk -v start="$3" -v first="$4" -v last="$5" -v passed="$6" '
        NR==1 {next}
        $1!=NR-2 || $2+$3!=120 || $4!=($3>=60 ? "true" : "false") {exit 1}
        $1==start && $3!=first {exit 1}
        $1>=start && $4=="true" {n++}
        END {if (NR!=42 || $3!=last || n+0!=passed) exit 1}
    ' "$d/levels"
}
check_duck 5 0 30 65 33 2
check_duck 5 3 30 65 56 6
check_duck 5 4 30 65 63 11
check_duck 5 4 20 56 59 0
check_duck 6 4 20 67 62 21

"$quad" run "$fair/slime.quad" "$fair/duck.quad" "$fair/judge.quad" \
    --until 40s --every 1s --set pump.speed=5@0s --set pump.speed=4@30s \
    --changes --observe ready >"$d/lamp"
awk '/^@/ {tick=$5} /^[+-]/ {print tick,$0}' "$d/lamp" >"$d/changes"
printf 'tick=0 + ready false\ntick=24000000 - ready false\ntick=24000000 + ready true\n' |
    cmp - "$d/changes"

"$quad" run "$fair/bell.quad" --trace "$fair/bell.trace" --verify >"$d/bell"
awk '/^\+ bell/ {print $4}' "$d/bell" >"$d/verdicts"
printf 'excluded\npossible\nforced\n' | cmp - "$d/verdicts"
grep -q 'possible .*first=0+\[5/1,5/1\]' "$d/bell"
"$quad" run "$fair/ghost.quad" --joint | grep -q 'answers=6$'
"$quad" run "$fair/ghost.quad" --trace "$fair/ghost.trace" --verify >"$d/hats"
grep -qx 'revise step=1 tick=1 lane=0 remove=2 add=0' "$d/hats"
grep -qx 'revise step=2 tick=2 lane=0 remove=4 add=0' "$d/hats"
grep -q '^revisions=4 steps=2 .*verified=yes' "$d/hats"
sed 's/correct 1 0 1/correct 1 0 0/' "$fair/ghost.trace" |
    "$quad" run "$fair/ghost.quad" --trace - --verify >"$d/opposite"
grep -qx 'revise step=2 tick=2 lane=0 remove=2 add=0' "$d/opposite"
echo 'Goblin fair: race, transfers, pump settings, bell and late reading passed'
