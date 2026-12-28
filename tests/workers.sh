#!/bin/sh
set -eu
quad=$1
dir=tests/data/observe
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
"$quad" explain "$dir/parallel.quad" | grep -q '^parallel: disjoint lanes'
"$quad" explain "$dir/models.quad" | grep -q '^serial: one model owner'
"$quad" run "$dir/models.quad" --trace "$dir/models.trace" --policy fidelity --workers 4 --verify --quiet |
    grep -q '^workers=1 partitions=1 mode=one model owner'
for count in 0 17; do
    if "$quad" run "$dir/parallel.quad" --trace "$dir/parallel.trace" --workers "$count" 2>/dev/null; then exit 1; fi
done
for program in parallel coupled fidelity; do
    case "$program" in
        parallel) modes="continuous incremental deferred composed auto" ;;
        coupled) modes="continuous incremental composed auto" ;;
        fidelity) modes="continuous incremental composed auto fidelity" ;;
    esac
    for policy in $modes; do
        for n in 1 2 3 4; do
            "$quad" run "$dir/$program.quad" --trace "$dir/$program.trace" --policy "$policy" --workers "$n" --verify >"$d/log"
            grep -q "^workers=$n partitions=$n " "$d/log"
            grep -E '^(@|[+-] lane|refused|model=|groups |revisions=)' "$d/log" >"$d/out"
            if [ "$n" = 1 ]; then cp "$d/out" "$d/serial"; else cmp "$d/serial" "$d/out"; fi
        done
    done
done
echo 'Workers: serial results, order, model fallback and refusal matched across four worker counts'
"$quad" run "$dir/mixed.quad" --trace "$dir/mixed.trace" --verify --workers 4 --quiet |
    grep -q 'workers=1 partitions=1 mode=one mixed boundary'
"$quad" run "$dir/transaction.quad" --commit "$dir/transaction.trace" --verify --workers 3 --quiet |
    grep -q 'workers=1 partitions=1 mode=authoritative journal'
