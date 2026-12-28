# Compare two runs with the same workload, worker count and binary layout.
# Elapsed times and the number of missed time targets can vary.
BEGIN { FS="," }
FNR==1 { run++; scenario=""; metadata="" }
/^# case=/ { scenario=substr($0,8); metadata=""; next }
/^# lanes=/ {
    if ($0 !~ / verified=yes$/) error("missing verification")
    metadata=$0
    sub(/ compile_us=.*/, "", metadata)
    next
}
/^method,/ {
    if (!header) header=$0
    if (header!=$0 || NF!=20) error("unexpected measurement schema")
    next
}
{
    if (!header || !metadata || !scenario || NF!=20) error("unexpected measurement")
    key=scenario "/" $1 "/" $2
    value=metadata " " $10 " " $11 " " $12 " " $13 " " $14 " " $15 " " $18 " " $19 " " $20
    if (run==1) {
        if (key in baseline) error("duplicate control " key)
        baseline[key]=value
        total++
    } else {
        if (!(key in baseline)) error("unexpected or duplicate measurement " key)
        if (value!=baseline[key]) error("different costs or counts for " key)
        delete baseline[key]
    }
}
function error(reason) {
    print FILENAME ":" FNR ": " reason
    failed=1
    exit 1
}
END {
    if (failed) exit 1
    if (run!=2 || !total) error("expected two nonempty measurement files")
    for (key in baseline) error("missing measurement " key)
    print total " configurations agree on workload, work, storage and output counts"
}
