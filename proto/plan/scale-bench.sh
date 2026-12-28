#!/bin/sh
set -eu
exe=${1:-build/quad-plan}
workers=${2:-4}
ticks=${TICKS:-128}
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT

case_run() {
    program=$1
    n=$2
    shape=$3
    echo "# case=$program-$shape-$n"
    sed -E "s/lanes: *[0-9]+/lanes:$n/" "proto/plan/examples/$program.quad" >"$dir/source"
    awk -v n="$n" -v ticks="$ticks" -v shape="$shape" -v program="$program" 'BEGIN {
        if (shape=="all" || shape=="cluster" || shape=="scatter" || shape=="join") print "watch all"
        else printf "watch 0 %d %d\n", int(n/2), n-1
        for(t=0;t<ticks;t++) {
            if (shape=="promotion" && t%16==8) print "watch all"
            if (shape=="promotion" && t%16==10) printf "watch 0 %d %d\n",int(n/2),n-1
            if (shape=="cycle" && t%8==0) print "fields cycle"
            if (shape=="cycle" && t%8==7) print "fields *"
            if (shape=="sensor") {
                printf "step 1:%d\n",1-t%2
                continue
            }
            if (shape=="cluster" || shape=="scatter") {
                printf "step 0"
                k=int(n/128)
                for (i=0;i<k;i++) {
                    lane=shape=="cluster" ? ((t*17)%128)*k+i:128*i+(t*17)%128
                    printf " %d=1",lane
                }
            } else if (shape=="dense" || shape=="reencoded") {
                printf "step %d",t%2
                for(j=(shape=="dense" ? 0:t%2);j<n;j+=2) printf " %d=%d",j,1-t%2
            } else if (shape=="join") {
                printf "step %d %d=%d",t%4,(t*137)%n,3-t%4
            } else {
                u=t%2
                patch=program=="coupled" ? u+2:1-u
                printf "step %d %d=%d",u,(t*157)%n,patch
            }
            print ""
        }
    }' >"$dir/workload"
    "$exe" scale "$dir/source" "$dir/workload" --workers "$workers" --budget-us 1000 --budget-bytes 1048576
}

for n in 256 8192 65536 262144; do
    case_run persistent "$n" sparse
done
for n in 1024 65536; do
    case_run shift "$n" all
    case_run shift "$n" sparse
done
case_run shift 65536 cluster
case_run shift 65536 scatter
case_run shift 65536 dense
case_run shift 65536 reencoded
case_run shift 65536 promotion
case_run checked 65536 sensor
case_run coupled 65536 sparse
case_run coupled 65536 all
case_run rules 8192 join
case_run fidelity 8192 cycle
