#!/bin/sh
set -eu
exe=$1
examples=proto/plan/examples
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT

expect() {
    grep -Fqx "$1" "$scratch/out" || { cat "$scratch/out"; echo "missing $1" >&2; exit 1; }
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
expect 'reachable_sets=16 predictive_classes=8 replay=3 deferred=eligible'
"$exe" explain "$examples/ports.quad" >"$scratch/out"
expect 'answer[0] report depends on rx tx'
expect 'predictive commands data'
"$exe" explain "$examples/correlation.quad" >"$scratch/out"
expect 'successor depends on mode'
expect 'reachable_sets=3 predictive_classes=3 replay=1 deferred=eligible'
"$exe" explain "$examples/identified.quad" >"$scratch/out"
expect 'unique from any start: state_commands=never answer_commands=never state_evidence=2 answer_evidence=2'
"$exe" explain "$examples/rotation.quad" >"$scratch/out"
expect 'reachable_sets=7 predictive_classes=7 replay=2 deferred=prefix needed to validate readings'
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
