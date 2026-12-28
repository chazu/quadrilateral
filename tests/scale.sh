#!/bin/sh
set -eu
memory=$1
bench=$2
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
"$memory" --quick >"$d/account"
"$bench" --quick <"$d/account" >"$d/results"
awk -F, '
NR==1 { if ($1!="case" || $NF!="verified") exit 1; next }
{
    if ($NF!="yes" || $3!=16 || $10!=5 || $27>$29 || $28>$29 || $17>$18 || $18>$19 || $19>$20) exit 1
    if ($9==1 && $30!=0) exit 1
    if ($1~/^rules-/ && ($31==0 || $35==0)) exit 1
    if ($1~/^shift-reencoded/ && $7!=0) exit 1
    if ($1~/^shift-dense/ && $7!=($3-1)*$2) exit 1
    if (!seen[$1]++) { n++; digest[$1]=$44 }
    if (digest[$1]!=$44) exit 1
    if ($8=="continuous" && $9==1) reference[$1]=$21
    if ($8=="auto" && $1~/^shift-sparse/ && $21>=reference[$1]) exit 1
}
END { if (n!=18 || NR!=167) exit 1 }
' "$d/results"
if "$bench" --quick --damage <"$d/account" >"$d/out" 2>"$d/log"; then exit 1; fi
grep -q 'tuples==answer' "$d/log"
# Bind the byte counts to the same trace and verified signed outputs.
awk 'NR==1 {$4=0} {print}' "$d/account" >"$d/wrong"
if "$bench" --quick <"$d/wrong" >"$d/out" 2>"$d/log"; then exit 1; fi
grep -q 'usage.hash==hash' "$d/log"
echo 'Scale: 18 families, 166 configurations and deliberate answer and accounting mismatches passed'
"$memory" --quick >"$d/again"
"$bench" --quick <"$d/again" >"$d/repeat"
awk -f tests/compare-bench.awk "$d/results" "$d/repeat"
awk -F, 'BEGIN {OFS=","} NR==2 {$21+=1} {print}' "$d/repeat" >"$d/corrupt"
if awk -f tests/compare-bench.awk "$d/results" "$d/corrupt" 2>"$d/error"; then exit 1; fi
grep -q 'measurement mismatch' "$d/error"
"$3" >"$d/profiles"
awk -F, '
NR==1 { if (NF!=20 || $NF!="verified") exit 1; next }
{
    if ($NF!="yes" || $3!=128 || $4!=5 || $8>$9 || $9>$10 || $10>$11) exit 1
    if (!seen[$1]++) { count++; digest[$1]=$19 }
    if (digest[$1]!=$19) exit 1
    if ($1=="ring-total" && $2=="auto" && ($12 || $13)) exit 1
    if ($1=="ring-switch" && $2=="auto" && $14!=8) exit 1
    if ($1=="clock-32" && $12!=($2=="one-tick" ? 4096 : 128)) exit 1
}
END { if (count!=8 || NR!=27) exit 1 }
' "$d/profiles"
echo 'Profiles: affine, word and temporal alternatives agree on the requested outputs'
