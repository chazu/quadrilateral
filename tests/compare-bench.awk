# Compare repetitions with the same build and machine ABI. Durations
# and missed time targets depend on host scheduling.
BEGIN { FS="," }
FNR==1 {
    if (NF!=45 || $1!="case" || $45!="verified") exit 1
    files++
    next
}
{
    key=$1 "/" $8 "/" $9
    line=""
    for (j=1;j<=NF;j++)
        if (j<=10 || (j>=21 && j<=25) || (j>=27 && j<=31) || (j>=33 && j<=35) || j>=39)
            line=line "/" $j
    if (files==1) {
        if (key in rows) exit 1
        rows[key]=line
        n++
    } else {
        if (!(key in rows) || rows[key]!=line) {
            print "measurement mismatch for " key >"/dev/stderr"
            exit 1
        }
        delete rows[key]
        compared++
    }
}
END { if (n!=166 || files!=2 || compared!=n) exit 1 }
