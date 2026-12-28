#!/bin/sh
set -eu
for demand in '0 7 31' all; do
    awk -v demand="$demand" 'BEGIN {
        print "watch " demand
        for (t=0;t<512;t++) {
            u=t%2
            printf "step %d %d=%d\n",u,t*157%4096,u+2
        }
    }' | "$1" bench proto/plan/examples/coupled.quad
done
