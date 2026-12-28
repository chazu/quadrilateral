#!/bin/sh
set -eu
quad=$1
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
ordinary() {
    "$1" check examples/ohm.quad
    "$1" run examples/ohm.quad
    "$1" ir examples/ohm.quad
    "$1" transfers examples/tank.quad
    "$1" run examples/tank.quad --until 200s --every 100s --show tank.volume,tank.outflow
    "$1" run examples/thermal.quad examples/detail-room.quad --until 20min --every 5min \
        --set study.visible=true@5min --set study.visible=false@15min \
        --show hall.temperature,study.coarse.temperature,study.fine.c0.temperature,study.fine.c3.temperature,door.power
}
if [ "$quad" = --capture ]; then ordinary "$2"; exit 0; fi
ordinary "$quad" >"$d/current"
cmp tests/data/observe/legacy.txt "$d/current"
if [ "$#" -ge 3 ]; then ordinary "$3" >"$d/before"; cmp "$d/before" "$d/current"; fi
columns=$(awk 'BEGIN {for(i=0;i<128;i++) printf "%stank.volume", i ? ",":""}')
"$quad" run examples/tank.quad --show "$columns" >"$d/repeated"
test "$(grep -c '^tank.volume ' "$d/repeated")" = 128
echo 'Legacy: plain check, IR, transfers, values, scheduled switches and repeated columns passed'
if [ "$#" -ge 2 ]; then
    "$2" "$d/saved" >"$d/client"
    cmp tests/data/observe/legacy-client.txt "$d/client"
    od -An -v -tx1 "$d/saved" | tr -d ' \n' >"$d/hex"
    printf '\n' >>"$d/hex"
    cmp tests/data/observe/legacy-snapshot.hex "$d/hex"
    echo 'Public API: old client values, hashes and snapshot bytes match'
fi
