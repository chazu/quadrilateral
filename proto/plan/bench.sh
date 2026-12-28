#!/bin/sh
set -eu
exe=$1
examples=proto/plan/examples

# No policy hints. Each scenario uses one compiled law and all methods
# receive byte-for-byte identical input.
for scenario in dense local sparse phases alternating; do
    echo "shift / $scenario"
    awk -v kind="$scenario" 'BEGIN {
        for (i=0; i<1024; ++i) {
            phase=kind
            if (kind=="phases") {
                k=i%192
                phase=k<64 ? "dense":k<128 ? "local":"sparse"
            }
            if (kind=="alternating") phase=i%2 ? "sparse":"local"
            if (phase!=last) {
                if (phase=="sparse") print "watch 0 7 41"
                else print "watch all"
                last=phase
            }
            u=phase=="local" ? 0:i%2
            printf "step %u %u=%u\n",u,(i*137)%1024,1-u
        }
    }' | "$exe" bench "$examples/shift.quad"
done
echo 'checked / sparse reading with validation'
awk 'BEGIN {
    print "watch 0 3"
    for (i=0; i<1024; ++i) printf "step 1:%u\n",1-i%2
}' | "$exe" bench "$examples/checked.quad"
echo 'persistent / no replay certificate'
awk 'BEGIN {
    print "watch 0"
    for (i=0; i<1024; ++i) printf "step 0 %u=1\n",i%128
}' | "$exe" bench "$examples/persistent.quad"

# Small demand with increasingly large input frames. One exception in
# each block preserves sorted lanes and a known number of updates.
for density in 16 128 512; do
    echo "shift / $density exceptions"
    awk -v n="$density" 'BEGIN {
        print "watch 0 23 31 87 123"
        for (t=0;t<256;++t) {
            printf "step %d",t%2
            block=1024/n
            for (j=0;j<n;++j) {
                offset=(t*17+j*41+int((t+1)*(j+1)*177/17))%block
                printf " %d=%d",j*block+offset,1-t%2
            }
            print ""
        }
    }' | "$exe" bench "$examples/shift.quad"
done
