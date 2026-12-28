#!/bin/sh
set -eu
exe=$1
dir=proto/plan/examples
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for policy in continuous incremental deferred auto composed; do
    "$exe" run "$dir/rules.quad" "$dir/rules.trace" --policy "$policy" --verify > "$tmp/output"
    awk '/^@/{rev=$1} /^rule=/{print rev,$0}' "$tmp/output" > "$tmp/$policy"
    cmp "$tmp/continuous" "$tmp/$policy"
done
check() { grep -Fqx "$1" "$tmp/auto"; }
check '@1 rule=closure a->c delta=+1'
check '@3 rule=paths a->c delta=+1'
check '@4 rule=paths a->c delta=-1'
check '@4 rule=advance a->c delta=+1'
check '@5 rule=closure a->c delta=-1'
check '@5 rule=secondOrder a->c delta=-1'
check '@7 rule=closure a->c delta=-1'
if grep -E '^@4 rule=pairs a->c|^@(3|5|6|9) rule=advance' "$tmp/auto"; then exit 1; fi
refuse() {
    if "$exe" explain "$tmp/bad" >"$tmp/out" 2>"$tmp/err"; then exit 1; fi
    grep -Fq "$1" "$tmp/err"
}
sed 's/"closure", support:"presence"/"closure", support:"count"/' "$dir/rules.quad" > "$tmp/bad"
refuse 'unsupported timing'
sed 's/from:"closure"/from:"secondOrder"/' "$dir/rules.quad" > "$tmp/bad"
refuse 'same-time rule cycle'
cat "$dir/correlation.quad" >"$tmp/bad"
cat >>"$tmp/bad" <<'END'
ab: #Fact & {field:"left", row:{source:"a",target:"b"}}
paths: #Rule & {body:#Follow,timing:"once",support:"count"}
END
refuse 'ambiguous evidence'
sed 's/source:"a"/source:"outside"/' "$dir/rules.quad" >"$tmp/bad"
refuse 'one ground arc'
echo 'Rules: five methods, multiplicity, cyclic deletion, timing and composition passed'
