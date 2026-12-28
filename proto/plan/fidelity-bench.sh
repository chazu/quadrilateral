#!/bin/sh
set -eu
exe=${1:-build/quad-plan}
p=proto/plan/examples/fidelity
for stride in 1024 2; do
    echo "Exception stride $stride"
    awk -v stride="$stride" 'BEGIN { for(t=0;t<24;t++) {
        print "fields cycle"
        print "watch 0 31 900"
        for(i=0;i<8;i++) {
            printf "step %d", (i+t)%2
            for(j=31%stride;j<1024;j+=stride) printf " %d=%d", j, (i+t+1)%2
            print ""
        }
        print "fields latest identity"
        print "fields *"
    }}' | "$exe" bench "$p.quad"
done
