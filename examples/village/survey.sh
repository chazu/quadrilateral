#!/bin/sh
# Run all 64 weather patterns. Each dry shift has twice the weight of rain.
set -eu
if [ "$#" -lt 1 ] || [ "$#" -gt 2 ]; then
    echo "Usage: sh examples/village/survey.sh DEPTH [MODEL]" >&2
    exit 2
fi
depth=$1
model=${2:-examples/village/supper.quad}
village=${VILLAGE:-build/village}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT

patterns() {
    if [ "${#1}" -eq 6 ]; then
        "$village" --depth "$depth" --model "$model" --weather "$1" >"$d/run"
        awk -v weight="$2" '/^Supper for / { print $3, weight }' "$d/run"
    else
        patterns "${1}D" "$((2 * $2))"
        patterns "${1}R" "$2"
    fi
}

patterns "" 1 >"$d/results"
awk '
    { n[$1]++; w[$1]+=$2; total+=$2 }
    END {
        if (NR != 64 || total != 729) exit 1
        print "guests patterns weight"
        for (i=0; i<=9; i++)
            if (n[i]) printf "%6d %8d %6d\n", i, n[i], w[i]
        printf "   all %8d %6d\n", NR, total
    }
' "$d/results"
