#!/bin/sh
set -eu
exe=$1
p=proto/plan/examples
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
bad() {
    if "$exe" "$@" >"$d/out" 2>"$d/err"; then exit 1; fi
}
bad commit "$p/guess.quad" "$p/authority.trace"
grep -q 'no causal strategy' "$d/err"
bad commit "$p/shift.quad" "$p/authority.trace"
grep -q 'requires a declared authority' "$d/err"
bad run "$p/authority.quad" "$p/authority.trace"
grep -q 'requires explain or commit' "$d/err"
sed 's/choose:"successor"/choose:"output"/' "$p/authority.quad" >"$d/rights"
bad explain "$d/rights"
grep -q 'full-state authority' "$d/err"
sed '/^owner:/d' "$p/guess.quad" >"$d/partial"
bad explain "$d/partial"
grep -q 'expected a total relation' "$d/err"
"$exe" commit "$p/authority.quad" "$p/authority.trace" --verify >"$d/out"
grep -q 'refused=contradiction candidate_tick=5 revision=1 tick=2' "$d/out"
grep -q 'refused=contradiction candidate_tick=5 revision=2 tick=5' "$d/out"
grep -q '^@4 parent=3 tick=2 rows=3' "$d/out"
grep -q '^- row=9 .*life=2' "$d/out"
grep -q '^+ row=5 op=start .*life=3' "$d/out"
grep -q 'revisions=7 tick=3 journal=7 starts=3 live=0 refused=3 verified=yes' "$d/out"

# An independent replica reads only the published differences.
check() {
    awk '
    function v(pos,   a) { split($pos,a,"="); return a[2]+0 }
    function check_frame(   t,st,life,i) {
        if (!rev) return
        if (count!=n) exit 1
        for(i=1;i<=n;i++) {
            if (!(i in row)) exit 1
            if (op[i]=="op=start") {
                if (life) exit 1
                life=id[i]; st=2
            } else if (op[i]=="op=step") {
                if (!life || life!=id[i]) exit 1
                t++
                if (input[i]) st=5-st
                if (has_guard[i] && guard[i]!=st) exit 1
            } else {
                if (op[i]!="op=end" || !life || life!=id[i]) exit 1
                life=0
            }
            if (tick[i]!=t || state[i]!=st || answer[i]!=st-2) exit 1
        }
        if (time!=t || current!=life || (life && view!=st-2)) exit 1
    }
    /^@/ {
        check_frame()
        if (v(2)!=rev || substr($1,2)+0!=rev+1) exit 1
        rev++; time=v(3); n=v(4)
    }
    /^[+-] row=/ {
        i=v(2)
        if ($1=="-") {
            if (row[i]!=substr($0,3)) exit 1
            count--; delete row[i]
        } else {
            if (i in row) exit 1
            row[i]=substr($0,3); count++; op[i]=$3; tick[i]=v(4)
            id[i]=v(5); state[i]=v(6); answer[i]=v(7); input[i]=v(8)
            has_guard[i]=NF>8; guard[i]=v(9)
        }
    }
    /^- live=/ { if (v(2)!=current || v(3)!=view) exit 1; current=0 }
    /^\+ live=/ { if (current) exit 1; current=v(2); view=v(3) }
    /^refused=/ { if (v(3)!=rev || v(4)!=time) exit 1 }
    /^revisions=/ { check_frame(); if (v(1)!=rev || v(2)!=time || v(3)!=count || v(5)!=current) exit 1; done=1 }
    END { if (!done) exit 1 }' "$1"
}
check "$d/out"
awk 'BEGIN {
    print "try restore"; print "batch start"; print "mark"
    for (i=1;i<=32;i++) {
        printf "try batch"
        for (j=1;j<i;j++) printf " 0"
        print " 0:3"
        print "batch 1:3"; print "restore"
    }
    print "try batch end start 0:3"; print "batch end start 0:2"
}' >"$d/failures"
"$exe" commit "$p/authority.quad" "$d/failures" --verify >"$d/out"
check "$d/out"
test "$(grep -c '^refused=contradiction' "$d/out")" = 33
grep -q 'refused=contradiction candidate_tick=32 revision=63 tick=0' "$d/out"
grep -q '^revisions=66 tick=1 journal=4 starts=2 live=2 refused=34 verified=yes' "$d/out"

awk 'BEGIN {
    print "batch start"; print "mark"
    for (i=1;i<=32;i++) {
        for(j=1;j<=12;j++) print "batch " (i+j)%2
        for(j=1;j<=12;j++) print "correct " (j+1) " " (i+j+1)%2
        print "batch end start 0 end start 1"; print "restore"
    }
}' >"$d/edits"
"$exe" commit "$p/authority.quad" "$d/edits" --verify >"$d/out"
check "$d/out"
grep -q '^revisions=833 tick=0 journal=1 starts=65 live=1 refused=0 verified=yes' "$d/out"
sed 's/history:64/history:3/' "$p/authority.quad" >"$d/small"
printf 'batch start\ntry batch 0 1 1\ntry correct 1 1\nbatch 0 1\n' | "$exe" commit "$d/small" --verify >"$d/out"
check "$d/out"
grep -q 'refused=capacity candidate_tick=2 revision=1 tick=0' "$d/out"
grep -q '^revisions=2 tick=2 journal=3 starts=1 live=1 refused=2 verified=yes' "$d/out"
echo 'Authority: 32 failure positions, 384 corrections, lifecycle, restore and signed replica passed'
