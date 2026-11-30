#!/bin/bash
# run.sh [BUILD] [--update]: the regression cases, with the rate kernel and with the group step.
# It builds the library in BUILD (default: build/regress) and the runner, runs each case in both modes,
# and compares each line with the expected files. With --update it writes the expected files.
# A line has the end values, the count of the steps, the stocks below zero, and the hash of the world.
cd "$(dirname "$0")/../.." || exit 2
B=${1:-build/regress}; D=tests/regress; I=$D/in; R=$B/regress-runner
make BUILD="$B" "$B/libquad.a" "$B/libquadkernels.a" > /dev/null || exit 2
cc -O2 -std=c11 -Iinclude -Isrc -Ikernels $D/runner.c "$B/libquadkernels.a" "$B/libquad.a" -o "$R" || exit 2
TO=$(command -v timeout || command -v gtimeout)
run() {
    local name=$1; shift
    local out
    out=$(QUAD_GROUP=$G ${TO:+$TO ${TMO:-120}} "$R" "$@" 2>&1 | grep -v 'net change' | tr '\n' ' ' | sed -E 's/ +/ /g; s/ runs [0-9]+//; s/ $//')
    printf "%-14s %s\n" "$name:" "${out:-TIMEOUT}"
}
cases() {
    local E=examples W=$I/ways G_=$I/gain N=$I/noise
    run "kxg-10"      $W/through.quad --until 6000 --every 600 --from 2400 --show basin.volume
    run "kxg-1000"    $W/through1000.quad --until 200000 --every 10000 --from 20000 --show basin.volume
    run "kb8-trace"   $W/trace-flow.quad --until 6000 --every 600 --from 2400 --show basin.volume
    run "kb8-pieces"  $W/pieces.quad --until 6000 --every 600 --from 2400 --show basin.volume
    run "1ob-small"   $W/small.quad --until 43200 --every 10800 --from 10800 --show tank.volume
    run "two-kernels" $W/two-kernels.quad --until 100000 --every 10000 --from 20000 --show tank.volume
    run "control"     $W/control.quad --until 200000 --every 20000 --from 20000 --show a.volume,b.volume
    run "kxg+wall"    $E/thermal.quad $W/through.quad $W/rooms.quad --until 20000 --every 4000 --from 4000 --show basin.volume
    run "tank-readme" $E/tank.quad --until 1200 --every 120 --from 600 --show tank.volume
    run "fire-decay"  $E/thermal.quad $E/fire.quad --until 7200 --every 7200 --show stove.wood
    run "plant-10h"   $E/thermal.quad $E/plant.quad --until 36000 --every 9000 --from 9000 --show bunker.coal,turbine.electric --set bunker.feed=0.5@0 --set turbine.valve=22500@2400 --set draft2.conductance=15000@10800 --set draft2.conductance=230000@16200 --set bunker.feed=0.25@19800
    run "ysx-jump"    $W/tank0.quad --until 100500 --every 100500 --show tank.volume --set tank.inflow=0.002@100000
    run "4v9-inputs"  $W/heat.quad --until 36000 --every 18000 --show store.power --set store.power=1500@10 --set store.power=0@10.001 --set store.power=1500@10.002
    run "vdp-unset"   $G_/unset.quad --until 6000 --every 600 --from 2400 --show tank.volume --set tank.empties=100@0
    run "vdp-range2"  $G_/range2.quad --until 6000 --every 600 --from 2400 --show tank.volume
    run "vdp-pump_in" $G_/pump_in.quad --until 3000 --every 300 --from 1500 --show a.volume,b.volume --set pump.most=0.01@0
    run "vdp-pump_rg" $G_/pump_rg.quad --until 3000 --every 300 --from 1500 --show a.volume,b.volume
    run "c7d-multi"   $G_/multi.quad --until 6000 --every 600 --from 2400 --show tank.volume
    run "c7d-multi1"  $G_/multi1.quad --until 6000 --every 600 --from 2400 --show tank.volume
    run "c7d-multi3"  $G_/multi3.quad --until 6000 --every 600 --from 2400 --show tank.volume
    run "dhd-charge"  $G_/charge.quad --until 10000 --every 1000 --show pair.a,pair.b
    run "dhd-osc"     $G_/osc.quad --until 2000 --every 100 --show osc.x
    run "dhd-minus1"  $G_/minus1.quad --until 2000 --every 200 --from 1000 --show basin.volume
    run "dhd-sc18"    $G_/sc18.quad --until 500 --every 100 --show tank.volume
    run "mm"          $G_/mm.quad --until 300 --every 50 --show tank.volume
    run "ysx-wake"    $G_/wake.quad --until 100500 --every 100500 --show tank.volume --set pump.rate=1@100000
    run "ysx-quadleak" $G_/quadleak.quad --until 100500 --every 100500 --show tank.volume --set tank.inflow=1@100000
    run "txi-pieces0" $N/pieces0.quad --until 6000 --every 557 --from 2400 --show store.stock
    run "txi-pieces"  $N/pieces.quad --until 6000 --every 557 --from 2400 --show store.stock
    run "pieces1000"  $N/pieces1000.quad --until 6000 --every 557 --from 2400 --show store.stock
    run "lop-heater"  $E/thermal.quad $N/thermowall-20000.quad --until 200000 --every 20000 --from 100000 --show hall.temperature
    run "lop-dose"    $N/dose.quad --until 40000 --every 4000 --from 20000 --show basin.volume
    run "lop-slow"    $N/through-slow.quad --until 10000000 --every 1000000 --from 5000000 --show basin.volume
    run "ratio0"      $N/ratio0.quad --until 6000 --every 600 --from 2400 --show basin.volume
    run "a43-pipe-12h" $E/thermal.quad $N/pipe.quad --until 43200 --every 10800 --show condenser.temperature
    # the wall as content, with 6 decimals for the temperature (ADR 0030)
    run "a43-pipe-law" $N/thermal-law.quad $N/pipe.quad --until 43200 --every 10800 --show condenser.temperature
    # a marked wall: the kernel `heat` computes its law (ADR 0029). The same lines as with the wall as content
    run "a43-pipe-heat" $N/thermal-heat.quad $N/pipe.quad --until 43200 --every 10800 --show condenser.temperature
    run "heater-heat" $N/thermal-heat.quad $N/thermowall-20000.quad --until 200000 --every 20000 --from 100000 --show hall.temperature
    run "plant-heat"  $N/thermal-heat.quad $E/plant.quad --until 36000 --every 9000 --from 9000 --show bunker.coal,turbine.electric --set bunker.feed=0.5@0 --set turbine.valve=22500@2400 --set draft2.conductance=15000@10800 --set draft2.conductance=230000@16200 --set bunker.feed=0.25@19800
    # the standard library of heat: the kernel computes the law of each room and of the wall
    run "heat-rooms"  library/heat.quad $E/heat-rooms.quad --until 1800 --every 600 --show living.temperature,cellar.temperature
    # the examples in other domains: animals, a chemical plant, a satellite and a tribe
    run "predators"   $E/predators.quad --until 1261440000 --every 315360000 --show lowland.animals,foxes.animals --set valley.rain=0.4@473040000 --set valley.rain=1@536112000 --set trapper.effort=0.1@788400000
    run "reactor"     library/heat.quad $E/reactor.quad --until 21600 --every 5400 --show vessel.temperature,product.gas --set heater.power=40000@0 --set heater.power=0@2100 --set pump.conductance=85@2100 --set n2valve.setting=0.01@2100 --set h2valve.setting=0.00216@2100 --set pump.conductance=5@10800 --set n2valve.setting=0@12000 --set h2valve.setting=0@12000 --set pump.conductance=85@14400 --set n2valve.setting=0.01@15600 --set h2valve.setting=0.00216@15600
    run "satellite"   library/heat.quad $E/satellite.quad --until 5700 --every 1900 --show bus.temperature,battery.level,station.data
    # a law in an `if` block (ADR 0031): the pot cools at 20 W above 283 K and at 5 W below. The exact end is 281.15 K.
    # Content with a block always has the group step, so the two modes give the same line. The satellite has a block also
    run "block-down"  library/heat.quad $I/blocks/two-speeds.quad --until 7200 --every 3600 --show pot.temperature,pot.power
    run "tribe"       $E/tribe.quad --until 4730400000 --every 1576800000 --show band.people,camp.huts --set sky.storm=0.9@1728000000 --set sky.storm=0@1728259200
    # leaks to zero, bands, and other inputs of the checks of 2026-11-26
    for f in sat18 sat-16 lin18 m4 m5 mix18; do
        run $f $I/hunt5/$f.quad --until 300 --every 300 --show tank.volume
        run $f-10 $I/hunt5/$f.quad --until 300 --every 10 --show tank.volume
    done
    run mm-300 $G_/mm.quad --until 300 --every 300 --show tank.volume
    run mmoneside-600 $I/hunt7/mmoneside.quad --until 600 --every 600 --show tank.volume
    run mmoneside-7 $I/hunt7/mmoneside.quad --until 600 --every 7 --show tank.volume
    run mmmost-600 $I/hunt7/mmmost.quad --until 600 --every 600 --show tank.volume
    run oneside-500 $I/hunt7/oneside.quad --until 3000 --every 500 --from 2000 --show tank.volume
    run q2bal $I/hunt6/q2bal.quad --until 2000 --every 10 --from 1000 --show tank.volume
    run q2band $I/hunt6/q2band.quad --until 1000 --every 10 --show tank.volume
    run band $I/hunt6/band.quad --until 300 --every 300 --show tank.volume
    run netscale0 $I/hunt6/netscale0.quad --until 20000 --every 1000 --show tank.volume
    run mmtaprange $I/hunt6/mmtaprange.quad --until 300 --every 50 --show tank.volume
    run r2share $I/hunt6/r2share.quad --until 300 --every 50 --show stove.wood
    run chain12 $I/hunt6/chain12-9t.quad --until 5 --every 5 --show c.x0
    run q2 $I/stock/q2.quad --until 2000 --every 500 --show tank.volume
    run cascade2 $I/stock/cascade2.quad --until 600 --every 60 --show a.volume,b.volume
}
bad=0
for G in 0 1; do
    mode=$([ $G = 1 ] && echo group || echo kernel)
    cases > "$B/regress-$mode.txt"
    if [ "$2" = "--update" ]; then
        cp "$B/regress-$mode.txt" $D/expected-$mode.txt
        echo "$mode: wrote $D/expected-$mode.txt"
    elif diff -u $D/expected-$mode.txt "$B/regress-$mode.txt" > "$B/regress-$mode.diff"; then
        echo "$mode: $(wc -l < $D/expected-$mode.txt | tr -d ' ') cases, no difference"
    else
        echo "$mode: differences (the full list is in $B/regress-$mode.diff)"
        grep '^[+-][^+-]' "$B/regress-$mode.diff" | head -20
        bad=1
    fi
done
exit $bad
