#!/bin/sh
set -eu
case "$1" in
    /*) exe=$1 ;;
    *) exe=$PWD/$1 ;;
esac
examples=proto/plan/examples
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT

expect() {
    grep -Fqx -e "$1" "$scratch/out" || { cat "$scratch/out"; echo "missing $1" >&2; exit 1; }
}
refuse() {
    message=$1
    shift
    if "$exe" "$@" >"$scratch/out" 2>"$scratch/err"; then
        echo "expected refusal: $*" >&2
        exit 1
    fi
    grep -Fq "$message" "$scratch/err" || { cat "$scratch/err" >&2; exit 1; }
}
"$exe" explain "$examples/shift.quad" >"$scratch/out"
expect 'answer[0] latest depends on c'
expect 'answer[1] oldest depends on a'
expect 'field latest replay=1'
expect 'field oldest replay=3'
expect 'reachable_sets=16 predictive_classes=8 replay=3 deferred=eligible'
"$exe" explain "$examples/ports.quad" >"$scratch/out"
expect 'answer[0] report depends on rx tx'
expect 'predictive commands data'
"$exe" explain "$examples/correlation.quad" >"$scratch/out"
expect 'successor depends on mode'
expect 'field left replay=0'
expect 'field right replay=0'
expect 'joint replay=1'
expect 'reachable_sets=3 predictive_classes=3 replay=1 deferred=eligible'
"$exe" explain "$examples/identified.quad" >"$scratch/out"
expect 'unique from any start: state_commands=never answer_commands=never state_evidence=2 answer_evidence=2'
"$exe" explain "$examples/rotation.quad" >"$scratch/out"
expect 'reachable_sets=7 predictive_classes=7 replay=2 deferred=eligible'
expect 'validation=check before eviction'
"$exe" explain "$examples/persistent.quad" >"$scratch/out"
expect 'reachable_sets=2 predictive_classes=2 replay=never deferred=persistent observer differences'

sed 's/history: 3/history: 2/' "$examples/shift.quad" >"$scratch/short.quad"
"$exe" explain "$scratch/short.quad" >"$scratch/out"
expect 'reachable_sets=16 predictive_classes=8 replay=3 deferred=insufficient history capacity'
sed 's/unit.third/unit.missing/' "$examples/shift.quad" >"$scratch/bad.quad"
refuse 'expected a resolved' explain "$scratch/bad.quad"
sed 's/path: "unit.c"/path: "unit.input"/' "$examples/shift.quad" >"$scratch/bad.quad"
refuse 'not a function' explain "$scratch/bad.quad"
sed 's/\.first == \.b/.input == .b/' "$examples/shift.quad" >"$scratch/bad.quad"
refuse 'missing successor' explain "$scratch/bad.quad"
sed 's/path: "unit.input"/path: "unit.b"/' "$examples/shift.quad" >"$scratch/bad.quad"
refuse 'ambiguous input axis' explain "$scratch/bad.quad"
cat "$examples/shift.quad" >"$scratch/bad.quad"
cat >>"$scratch/bad.quad" <<'END'
#Guard: #Observe & {lo: %count, hi: %count, guard: .lo <= .hi}
illegal: #Guard & {path: "unit.a", lo: 2, hi: 1}
END
refuse 'put equations on the phenomenon' explain "$scratch/bad.quad"
echo 'Planner: source dependencies, bounds and compile refusals passed'

run() {
    "$exe" run "$examples/$1.quad" "$examples/$2.trace" --verify --policy "$3" >"$scratch/out"
    grep -q 'verified=yes$' "$scratch/out"
    # Preserve empty revisions and tuple ordering, ignoring method counters.
    sed -e 's/ policy=.*//' -e '/^revisions=/d' "$scratch/out" >"$scratch/result"
}
for pair in "shift switch" "shift refine" "correlation correlation" "correlation narrow" "identified identified" "rotation rotation" "checked checked" "guard guard"; do
    set -- $pair
    run "$1" "$2" continuous
    cp "$scratch/result" "$scratch/full"
    for policy in incremental deferred auto; do
        run "$1" "$2" "$policy"
        cmp "$scratch/full" "$scratch/result"
    done
done
run shift switch auto
grep -Eq 'continuous=[1-9][0-9]* incremental=[1-9][0-9]* deferred=[1-9][0-9]* ' "$scratch/out"
grep -q 'tick=10 policy=continuous reason=widen' "$scratch/out"
run shift refine auto
expect '+ lane=0 latest=0 oldest=1'
grep -q '^@6 tick=4 .* transitions=1 ' "$scratch/out"
grep -q '^@7 tick=4 .* transitions=3 ' "$scratch/out"
run correlation narrow auto
grep -q '^@4 tick=2 .* transitions=0 .* changed=0' "$scratch/out"
run correlation correlation auto
expect '+ lane=0 left=1 right=0'
expect '- lane=0 left=1 right=1'
refuse 'insufficient history' run "$scratch/short.quad" --policy deferred
refuse 'persistent observer' run "$examples/persistent.quad" --policy deferred
run checked checked deferred
grep -q 'checks=2 guard_work=3' "$scratch/out"

printf 'watch 0\nstep 0:1\nstep 0:0\nstep 0:0\n' >"$scratch/input"
refuse 'reading contradicts history for lane 0' run "$examples/rotation.quad" "$scratch/input" --verify
refuse 'reading contradicts history for lane 0' run "$examples/rotation.quad" "$scratch/input" --verify --policy deferred
grep -q '^@3 tick=2' "$scratch/out"
if grep -q '^@4 ' "$scratch/out"; then exit 1; fi
for bad in 'fields previous previous' 'fields bogus' 'fields * previous' 'fields' 'step 0' 'step 0:2' 'step 2:1' 'step 0:1 4=1:1 4=0:0' 'watch 256' 'watch all none' 'watch 1 0' 'step 0:0 1=missing'; do
    echo "$bad" >"$scratch/input"
    refuse 'line 1 refused' run "$examples/identified.quad" "$scratch/input"
    test ! -s "$scratch/out"
done
echo 'Planner: all strategy streams agree, bad evidence and invalid requests refused'

"$exe" witness "$examples/persistent.quad" >"$scratch/out"
grep -q '^cycle (' "$scratch/out"
"$exe" witness "$examples/guard.quad" >"$scratch/out"
expect 'probe (1) 0:0'
expect 'answer B refused'
"$exe" witness "$examples/constant.quad" >"$scratch/out"
expect 'One predictive class. No history required.'
wide=proto/plan/tests/wide.quad
"$exe" explain "$wide" >"$scratch/out"
expect 'reachable_sets=127 predictive_classes=127 replay=6 deferred=eligible'
expect 'field a5 replay=1'
expect 'field a0 replay=6'
expect 'predictive commands w'
"$exe" witness "$wide" >"$scratch/out"
grep -q '^common suffix (5)' "$scratch/out"
printf 'watch 0 64\nstep 0 64=7\nfields a5\nstep 7\nstep 7\nstep 7\nstep 7\nstep 7\nfields *\nstep 1\n' >"$scratch/input"
"$exe" run "$wide" "$scratch/input" --policy deferred --verify --quiet >"$scratch/out"
grep -q 'verified=yes' "$scratch/out"
sed -e 's/u: bool, v: bool, w: bool/noise: bool, u: bool, v: bool, w: bool/' \
    -e 's/\.l == \.w/.l == (.w || (.v \&\& .noise))/' "$wide" >"$scratch/overflow.quad"
refuse 'more than 255 reachable sets' explain "$scratch/overflow.quad"
echo 'Planner: minimality witnesses, six-bit limits and state budget passed'

cp "$examples/shift.quad" "$scratch/program.quad"
cp "$examples/switch.trace" "$scratch/run.trace"
(cd "$scratch" && "$exe" run program.quad run.trace --decisions --verify >out)
grep -q 'policy=continuous' "$scratch/out"
grep -q 'policy=incremental' "$scratch/out"
grep -q 'policy=deferred' "$scratch/out"
if grep -q ' lane=' "$scratch/out"; then exit 1; fi
echo 'Planner: independent working directory and decision trace passed'

packed=proto/plan/tests/packed.quad
"$exe" explain "$packed" >"$scratch/out"
expect 'effective_inputs=8 packed_bits=4'
printf 'watch all\nstep 7 0=4 1=3 9=0 15=6 16=5\nstep 1\nstep 0 1=2 10=5\n' >"$scratch/input"
"$exe" run "$packed" "$scratch/input" --verify --policy deferred >"$scratch/out"
grep -q '^@2 .* packed=1 ' "$scratch/out"
grep -q '^@3 .* packed=0 ' "$scratch/out"
expect '+ lane=16 xbit=1 ybit=0 zbit=1'
echo 'Planner: packed and sparse frame replacement passed'
