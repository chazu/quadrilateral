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
