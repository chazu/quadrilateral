#!/bin/sh
# Runs 150 years of the tribe of tribe.quad, with storms at random times.
#
#   examples/tribe.sh          storms from the seed 1
#   examples/tribe.sh 7        other storms
#
# The language has no random number, so this script draws the storms and
# gives them to the run as inputs. A storm comes about each five years. It
# has a strength from 0.3 to 1, and it lasts from one to four days. One seed
# gives the same storms on each computer: the generator is the minimal
# standard generator of Park and Miller, in whole numbers.
set -eu
cd "$(dirname "$0")/.."

seed=${1:-1}
days=54750

sets=$(awk -v seed="$seed" -v days="$days" 'BEGIN {
    x = seed % 2147483647; if (x < 1) x = 1
    for (i = 0; i < 10; i++) x = (x * 16807) % 2147483647
    t = 0
    for (;;) {
        x = (x * 16807) % 2147483647; gap = 200 + x % 3250      # days to the next storm: 200 to 3449
        x = (x * 16807) % 2147483647; strength = 30 + x % 71    # in percent: 30 to 100
        x = (x * 16807) % 2147483647; stay = 1 + x % 4          # in days: 1 to 4
        t += gap
        if (t + stay >= days) break
        printf " --set sky.storm=%.2f@%dd --set sky.storm=0@%dd", strength / 100, t, t + stay
        t += stay
    }
}')

make -s build/quad
echo "storms (strength@start, then 0@end):$sets" | sed 's/ --set sky.storm=/ /g' >&2
# shellcheck disable=SC2086
build/quad run examples/tribe.quad --until ${days}d --every 1825d $sets \
    --show band.people,band.fed,herds.food,groves.food,river.food,larder.food,camp.huts
