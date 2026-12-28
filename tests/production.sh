#!/bin/sh
set -eu
quad=$1
dir=tests/data/observe
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
"$quad" check "$dir/basic.quad" >/dev/null
"$quad" ir "$dir/basic.quad" | grep -q '^observe signal: bool flag.active -> flag.active$'
"$quad" run "$dir/basic.quad" >"$d/view"
printf 'opposite  unknown\nsignal  unknown\n' | cmp - "$d/view"
"$quad" run "$dir/basic.quad" --observe signal --until 2s --every 1s \
    --set flag.active=true@1s --set flag.active=false@2s >"$d/table"
awk 'NR>1 {print $NF}' "$d/table" >"$d/values"
printf 'unknown\ntrue\nfalse\n' | cmp - "$d/values"
if "$quad" run "$dir/basic.quad" --observe missing >"$d/out" 2>&1; then exit 1; fi
grep -q 'invalid observation' "$d/out"
echo 'Production CLI: observation checks passed'
"$quad" run "$dir/basic.quad" --observe signal --changes --until 3s --every 1s \
    --set flag.active=true@1s --set flag.active=false@2s >"$d/deltas"
grep -q '^@4 .*previous=3 .*changes=0 ' "$d/deltas"
grep '^[+-]' "$d/deltas" >"$d/actual"
printf '+ signal unknown\n- signal unknown\n+ signal true\n- signal true\n+ signal false\n' | cmp - "$d/actual"
"$quad" run "$dir/lifetime.quad" --changes --until 3 --every 1 \
    --set signal.enable=true@1 --set signal.enable=false@2 --set signal.enable=true@3 >"$d/life"
grep -q '^- sample true lifetime=1' "$d/life"
grep -q '^+ sample true lifetime=2' "$d/life"
"$quad" run "$dir/quantity.quad" --changes --until 3 --every 1 \
    --set meter.x=0.001@0 --set meter.x=0.002@1 --set meter.x=0.003..0.005@2 --set meter.x=-0.004@3 >"$d/quantity"
grep -q '^@2 .*changes=1 ' "$d/quantity"
grep -q '^+ fine 0.0005 m' "$d/quantity"
grep -q '^+ reached unknown' "$d/quantity"
grep -q '^+ fine -0.001 m' "$d/quantity"
sed 's/kind:"%span"/kind:"%count"/' "$dir/quantity.quad" >"$d/bad"
if "$quad" check "$d/bad" >"$d/error" 2>&1; then exit 1; fi
grep -q 'quantity kind %count does not match' "$d/error"
"$quad" ir "$dir/history.quad" >"$d/history"
grep -q '^register\[0\] state before=unit.x after=unit.y initial=false$' "$d/history"
grep -q '^command\[0\] drive before=unit.u source=controller$' "$d/history"
grep -q '^reading\[0\] sensor after=unit.x source=meter$' "$d/history"
"$quad" run "$dir/joint.quad" --joint --input 1 >"$d/query"
grep -q '^rows=8 before=f commands=2 after=6 answers=6$' "$d/query"
"$quad" run "$dir/joint.quad" --joint --from 2 --to 3 | grep -q '^rows=1 before=4 commands=1 after=8 answers=8$'
"$quad" run "$dir/impossible.quad" --joint | grep -q '^rows=0 before=0 commands=0 after=0 answers=0$'
sed 's/path: "gate.left"/path: "gate.u"/' "$dir/joint.quad" >"$d/foreign"
if "$quad" check "$d/foreign" >"$d/err" 2>&1; then exit 1; fi
grep -q 'outside the current state' "$d/err"
printf 'watch 0\nstep 0\nstep 1\nfields left\nfields *\nwatch none\n' | \
    "$quad" run "$dir/joint.quad" --trace - --verify >"$d/joint"
grep -q '^+ lane=0 fields=3 tuples=9' "$d/joint" && exit 1
grep -q '^+ lane=0 fields=3 tuples=6' "$d/joint"
grep -q '^+ lane=0 fields=1 tuples=3' "$d/joint"
printf 'watch 0\ntry step 1:1 130=1:0\nstep 1:1\nstep @5 0:?\n' | \
    "$quad" run "$dir/history.quad" --trace - --verify >"$d/edit"
grep -q '^refused line=2 revision=1' "$d/edit"
grep -q '^@3 .*tick=5' "$d/edit"
printf 'watch 0\nstep @5 ?:?\nstep @7 0:?\nstep @9 1:?\ncorrect 1 0 1\ncorrect 1 0 ?\n' | \
    "$quad" run "$dir/history.quad" --trace - --verify >"$d/past"
grep -q '^revise step=3 tick=9 lane=0 remove=2 add=0' "$d/past"
grep -q '^revise step=3 tick=9 lane=0 remove=0 add=2' "$d/past"
grep -q 'commands.state=persistent .*evidence.state=1' "$d/history"
sed 's/edits:3/edits:3,proof:0/' "$dir/history.quad" >"$d/unknown"
"$quad" ir "$d/unknown" | grep -q 'predictive=unknown'
"$quad" run "$d/unknown" --joint --input 1:1 | grep -q 'answers=2'
sed 's/history: 3/history: 2/' "$dir/shift.quad" >"$d/short"
if "$quad" run "$d/short" --trace - --policy deferred </dev/null >"$d/log" 2>&1; then exit 1; fi
printf 'step 0\nstep 0\nstep 1\nwatch all\n' | "$quad" run "$d/short" --trace - --policy auto --verify --quiet | grep -q 'verified=yes'
printf 'watch 0\nstep 0\nstep 1\nstep 0\nstep 1\nstep ?\nfields latest\nfields *\n' | \
    "$quad" run "$dir/shift.quad" --trace - --policy deferred --verify >"$d/log"
grep -q 'reason=incomplete-suffix' "$d/log"
printf 'watch 1\nstep 0\nstep 1\nstep 1\nstep 0\nmark\nstep 1\nwatch 0\nrestore\nfields latest\n' | \
    "$quad" run "$dir/shift.quad" --trace - --verify >"$d/restart"
grep -q 'reason=restart lineage=2' "$d/restart"
"$quad" ir "$dir/coupled.quad" >"$d/net"
test "$(grep -c 'supplies 2 messages' "$d/net")" = 2
"$quad" ir "$dir/shift.quad" | grep -q '^unused register phase'
"$quad" ir "$dir/feedback.quad" | grep -q '^group 0 a.old b.old'
"$quad" ir "$dir/joint.quad" | grep -q '^composition joint: shared branch'
"$quad" run "$dir/coupled.quad" --trace "$dir/coupled.trace" --verify --policy composed --quiet | grep -q 'verified=yes'
printf 'watch 0\nstep 0\nstep 1\n' | "$quad" run "$dir/joint.quad" --trace - --verify --policy composed >"$d/shared"
grep -q 'reason=shared branch' "$d/shared"
printf 'watch 0\nstep 1\nstep 0\nstep ?\nstep 1\n' | "$quad" run "$dir/coupled.quad" --trace - --verify --policy composed >"$d/partial"
grep -q 'reason=omitted command' "$d/partial"
awk '/^a: #Node/ {a=$0;next} /^b: #Node/ {print;print a;next} {print}' "$dir/feedback.quad" >"$d/swapped"
printf 'watch 0\nstep 0\nstep 0\n' >"$d/swap"
for src in "$d/swapped" "$dir/feedback.quad"; do
    "$quad" run "$src" --trace "$d/swap" --policy composed --verify >"$d/result"
    if [ "$src" = "$d/swapped" ]; then cp "$d/result" "$d/reference"; fi
    cmp "$d/result" "$d/reference"
done
"$quad" explain "$dir/shift.quad" --observe latest >"$d/why"
grep -qx 'causes unit.c' "$d/why"
grep -qx 'complete suffix for this projection: 1' "$d/why"
grep -Eq '^common [^ ]+ [^ ]+$' "$d/why"
grep -q 'counterexample for predictive replay' "$d/why"
"$quad" explain "$d/short" | grep -q 'deferred unavailable: insufficient history'
"$quad" explain "$d/unknown" | grep -q 'proof unavailable'
"$quad" explain "$dir/coupled.quad" | grep -q '^repeat '
"$quad" explain "$dir/feedback.quad" >"$d/refplan"
"$quad" explain "$d/swapped" >"$d/plan"
cmp "$d/refplan" "$d/plan"
"$quad" check "$dir/facts.quad" >/dev/null
"$quad" ir "$dir/facts.quad" | grep -q 'fact a from first: north -> center'
"$quad" run "$dir/facts.quad" --changes --until 2 --every 1 \
    --set unit.x=true@0 --set unit.y=true@1 --set unit.x=false@2 >"$d/facts"
test "$(grep -c 'relation=facts source=north target=center delta=+1' "$d/facts")" = 2
grep -q 'relation=facts source=north target=center delta=-1' "$d/facts"
"$quad" ir "$dir/joins.quad" >"$d/matches"
grep -q '^relation paths presence input=facts matches=64$' "$d/matches"
grep -q '^relation reject presence input=facts matches=0$' "$d/matches"
"$quad" run "$dir/joins.quad" --changes --until 1 \
    --set input.x=true@0 --set input.y=true@0 --set input.z=true@0 >"$d/join"
grep -q '^relation=paths source=north target=south delta=+1' "$d/join"
grep -q '^relation=peers source=west target=center delta=+1' "$d/join"
if grep -q '^relation=reject ' "$d/join"; then exit 1; fi
sed 's/lower:2,upper:1/upper:1/' "$dir/joins.quad" >"$d/residual"
if "$quad" check "$d/residual" >"$d/errors" 2>&1; then exit 1; fi
grep -q 'unsupported relation' "$d/errors"
echo 'Relations: typed joins and residual obligations passed'
printf 'watch all\nstep 0 0=3 130=1\nstep 0 0=3\nstep 0\n' | \
    "$quad" run "$dir/counts.quad" --trace - --verify >"$d/counts"
grep -q '^relation=paths source=a target=c delta=+17161' "$d/counts"
test "$(grep -c '^relation=pairs source=a target=c ' "$d/counts")" = 2
sed 's/timing:"closure",support:"presence"/timing:"closure",support:"count"/' "$dir/counts.quad" >"$d/count-cycle"
if "$quad" check "$d/count-cycle" >"$d/log" 2>&1; then exit 1; fi
grep -q 'unsupported relation' "$d/log"
"$quad" check examples/thermal.quad tests/regress/in/noise/pipe.quad >/dev/null
sed 's/from:"reach"/from:"chain"/' "$dir/counts.quad" >"$d/illegal-cycle"
if "$quad" check "$d/illegal-cycle" >"$d/log" 2>&1; then exit 1; fi
grep -q 'same-time rule cycle' "$d/log"
sed 's/timing:"closure"/timing:"negation"/' "$dir/counts.quad" >"$d/negate"
if "$quad" check "$d/negate" >"$d/log" 2>&1; then exit 1; fi
grep -q 'unsupported relation' "$d/log"
for order in forward reverse; do
    if [ "$order" = forward ]; then cp "$dir/feedback-rule.quad" "$d/rule"
    else sed -e 's/^feed:/zfeed:/' -e 's/^finish:/afinish:/' "$dir/feedback-rule.quad" >"$d/rule"; fi
    "$quad" run "$d/rule" --changes --until 2 --every 1 \
        --set p.seed=true@1 --set p.seed=false@2 >"$d/$order"
done
cmp "$d/forward" "$d/reverse"
grep -q '^relation=paths source=a target=d delta=-1' "$d/reverse"
sed 's/timing:"closure"/timing:"next"/' "$dir/feedback-rule.quad" >"$d/future"
if "$quad" check "$d/future" >"$d/err" 2>&1; then exit 1; fi
grep -q 'positive current rule' "$d/err"
"$quad" ir examples/tank.quad "$dir/prediction.quad" | grep -q 'forecast tank tentative, tick 10^-6 s'
"$quad" run examples/tank.quad "$dir/prediction.quad" --changes >"$d/forecast"
grep -q '^+ forecast tentative revision=1 issued=0 horizon=' "$d/forecast"
printf 'predict 20 0 0\npredict 5 0 0\n' | "$quad" run "$dir/clock.quad" --trace - --verify >"$d/event"
grep -Fq '+ warning tentative possible revision=1 end=20 safe=9 first=0+[10/1,10/1]' "$d/event"
grep -Fq '+ warning tentative excluded revision=2' "$d/event"
printf 'predict 20\ninput 4 3\nadvance 1 4\n' >"$d/stale"
if "$quad" run "$dir/clock.quad" --trace "$d/stale" --verify >"$d/log" 2>&1; then exit 1; fi
grep -q 'time trace line 3' "$d/log"
printf 'predict 20\ninput 4 3\npredict 20\nadvance 3 4\n' | \
    "$quad" run "$dir/clock.quad" --trace - --verify | grep -q '^tick=4 verified=yes'
"$quad" run "$dir/clock.quad" --trace "$dir/clock.trace" --verify >"$d/clock"
grep -Fq '+ warning tentative possible revision=6 end=12 safe=7 first=4+[10/3,14/3]' "$d/clock"
grep -q '^tick=12 verified=yes' "$d/clock"
sed 's/advance 6 7/advance 6 8/' "$dir/clock.trace" >"$d/unsafe"
if "$quad" run "$dir/clock.quad" --trace "$d/unsafe" >"$d/log" 2>&1; then exit 1; fi
grep -q 'time trace line 7' "$d/log"
printf 'sample 10 0 0\nsample 20 0 0\ncorrect 1 ?\ncorrect 1 10 10\nseal\n' | \
    "$quad" run "$dir/clock.quad" --trace - --verify >"$d/history-event"
grep -q '^+ warning history possible' "$d/history-event"
grep -q '^+ warning sealed forced' "$d/history-event"
"$quad" explain "$dir/guess.quad" >"$d/guess"
grep -q 'strategy=refused' "$d/guess"
grep -q '^state=2 removed=2 defeating-command=' "$d/guess"
sed 's/inputs:"all"/inputs:"set",allowed:1/' "$dir/guess.quad" >"$d/known"
"$quad" ir "$d/known" | grep -q 'strategy=causal'
sed 's/reads:"state"/reads:"output"/' "$dir/authority.quad" >"$d/norights"
if "$quad" check "$d/norights" >"$d/log" 2>&1; then exit 1; fi
grep -q 'authority requires' "$d/log"
printf 'batch start 1 0\ntry batch 0 1 0:3\nbatch 0 1 0:2\n' | \
    "$quad" run "$dir/authority.quad" --commit - --verify >"$d/commit"
grep -q '^refused=contradiction revision=1 tick=2' "$d/commit"
grep -q '^revisions=2 tick=5 journal=6 refused=1 verified=yes' "$d/commit"
if "$quad" run "$dir/guess.quad" --commit - </dev/null >"$d/err" 2>&1; then exit 1; fi
grep -q 'causal strategy' "$d/err"
printf 'batch start 1\nmark\nbatch end start 0 end\nrestore\nbatch end start\n' | \
    "$quad" run "$dir/authority.quad" --commit - --verify >"$d/restored"
grep -q '^- row=6 op=end .*life=2' "$d/restored"
grep -q '^+ live=3 answer=0' "$d/restored"
"$quad" run "$dir/authority.quad" --commit "$dir/authority.trace" --verify >"$d/repairs"
grep -q '^revisions=7 tick=3 journal=7 refused=3 verified=yes' "$d/repairs"
grep -q '^- row=3 op=step tick=2 life=1 state=3' "$d/repairs"
sed 's/publish:"batch"/publish:"batch",corrections:1/' "$dir/authority.quad" >"$d/limited"
printf 'batch start 0 0\ntry correct 2 1\ncorrect 3 1\n' | "$quad" run "$d/limited" --commit - --verify >"$d/window"
grep -q '^revisions=2 tick=2 journal=3 refused=1 verified=yes' "$d/window"
"$quad" run "$dir/transaction.quad" --commit "$dir/transaction.trace" --verify >"$d/transaction"
grep -q 'revisions=5 tick=1 journal=3 refused=1 verified=yes' "$d/transaction"
awk '/^@/{v=$1} /^relation=reach source=a target=c delta=-1/{if (v=="@3") ok=1} END{exit !ok}' "$d/transaction"
"$quad" explain "$dir/fidelity.quad" >"$d/fidelity"
grep -q 'coarse .*depth=3 preserves cycle identity' "$d/fidelity"
grep -q 'unstable .*hidden causal dependency' "$d/fidelity"
grep -q 'missing .*missing invariant' "$d/fidelity"
grep -q 'forgetful .*persistent ambiguity' "$d/fidelity"
sed 's/history:3/history:2/' "$dir/fidelity.quad" >"$d/tiny"
"$quad" explain "$d/tiny" | grep -q 'coarse .*insufficient history'
sed 's/field:"identity"/field:"cycle"/' "$dir/fidelity.quad" >"$d/false-invariant"
if "$quad" check "$d/false-invariant" >"$d/log" 2>&1; then exit 1; fi
grep -q 'preserving every invariant' "$d/log"
"$quad" explain "$dir/regimes.quad" >"$d/schedules"
grep -q '^schedule onlyA .*depth=2' "$d/schedules"
grep -q '^schedule onlyB .*depth=2' "$d/schedules"
grep -q '^schedule any .*depth=persistent' "$d/schedules"
grep -q '^schedule stable .*depth=3' "$d/schedules"
"$quad" run "$dir/models.quad" --trace "$dir/models.trace" --policy fidelity --verify >"$d/maps"
grep -q 'model=thin from=full' "$d/maps"
grep -q 'model=full from=thin' "$d/maps"
grep -q 'revisions=13 .*verified=yes' "$d/maps"
"$quad" run "$dir/fidelity.quad" --trace "$dir/fidelity.trace" --verify --policy auto >"$d/switch"
grep -q '^model=recent from=coarse' "$d/switch"
grep -q '^model=fine from=recent' "$d/switch"
"$quad" run "$dir/fidelity.quad" --trace "$dir/fidelity.trace" --policy auto --promotion-budget 1 --verify >"$d/hold"
grep -q 'reason=promotion-budget' "$d/hold"
if grep -Eq '^model=(recent|coarse)' "$d/hold"; then exit 1; fi
sed 's/cost:1,owner/cost:1,when:"",owner/' "$dir/models.quad" >"$d/bad-guard.quad"
if "$quad" check "$d/bad-guard.quad" >"$d/bad-guard" 2>&1; then exit 1; fi
grep -q 'invalid empty or embedded zero in when' "$d/bad-guard"
"$quad" explain "$dir/chain.quad" >"$d/affine"
grep -q '^affine .*bits=32 .*blind=never target=16 full=31' "$d/affine"
"$quad" run "$dir/chain.quad" --trace "$dir/chain.trace" --verify >"$d/chain"
grep -q 'tick=15 free=16 target=unknown' "$d/chain"
grep -q 'tick=16 free=15 target=0' "$d/chain"
grep -q 'tick=31 free=0 target=1 state=1718048085' "$d/chain"
grep -q 'revisions=32 work=560 .*verified=yes' "$d/chain"
sed '32s/:1/:?/' "$dir/chain.trace" | "$quad" run "$dir/chain.quad" --trace - --verify >"$d/omit"
grep -q 'tick=31 free=1 target=1$' "$d/omit"
if printf 'read 0\nread 1\n' | "$quad" run "$dir/chain.quad" --trace - --verify >"$d/conflict" 2>&1; then exit 1; fi
grep -q 'inconsistent affine evidence' "$d/conflict"
sed 's/\.y0 == \.x1/.y0 == (.x1 \&\& .x0)/' "$dir/chain.quad" >"$d/nonlinear.quad"
if "$quad" check "$d/nonlinear.quad" >"$d/invalid" 2>&1; then exit 1; fi
grep -q 'unit.step0: non-affine equation' "$d/invalid"
sed 's/\.y0 == \.x1/.x0 == .command/' "$dir/chain.quad" >"$d/filter.quad"
if "$quad" check "$d/filter.quad" >"$d/invalid" 2>&1; then exit 1; fi
grep -q 'unsupported guard' "$d/invalid"
"$quad" explain "$dir/ring.quad" >"$d/words"
grep -q 'width=32 wrapping=unsigned periodic previous=-1 +0 +1 drive=current' "$d/words"
"$quad" run "$dir/ring.quad" --trace "$dir/ring.trace" --verify >"$d/ring"
grep -q 'revisions=21 tick=17 work=69632 ' "$d/ring"
grep -q 'tick=17 .*total=193497088' "$d/ring"
sed -e 's/seed:31/seed:4294967295/' -e 's/sites:4096/sites:3/' "$dir/ring.quad" >"$d/tiny.quad"
printf 'watch all\nstep 0 0\nstep 4294967295 4294967295\nwatch total\n' |
    "$quad" run "$d/tiny.quad" --trace - --verify >"$d/words"
grep -q '^@1 tick=0 policy=continuous 4294967295 0 1$' "$d/words"
grep -q '^@2 tick=1 policy=continuous 4294967280 0 16$' "$d/words"
grep -q '^@3 tick=2 policy=continuous 4294965118 4294967293 2172$' "$d/words"
grep -q '^@4 tick=2 policy=continuous total=4294967287$' "$d/words"
if printf 'step 4294967296 0\n' | "$quad" run "$dir/ring.quad" --trace - 2>/dev/null; then exit 1; fi
"$quad" explain "$dir/ring.quad" | grep -q 'sum=closed proof=sufficient bound=11 budget=11 replay=eligible'
for policy in auto deferred incremental; do
    "$quad" run "$dir/ring.quad" --trace "$dir/ring.trace" --verify --policy "$policy" >"$d/ring-$policy"
    sed -e 's/ policy=[^ ]*//' -e '/^revisions=/d' "$d/ring" >"$d/word-ref"
    sed -e 's/ policy=[^ ]*//' -e '/^revisions=/d' "$d/ring-$policy" | cmp "$d/word-ref" -
done
grep -q 'work=484 scans=0' "$d/ring-auto"
"$quad" explain "$dir/alternating.quad" | grep -q 'bound=63 budget=63 replay=eligible'
sed 's/history:63/history:62/' "$dir/alternating.quad" >"$d/short.quad"
"$quad" explain "$d/short.quad" | grep -q 'bound=63 budget=62 replay=insufficient history'
if "$quad" run "$d/short.quad" --trace - --policy deferred </dev/null 2>/dev/null; then exit 1; fi
awk 'BEGIN {for(i=0;i<130;i++) print "step 0 " (i%2); print "watch 0\nwatch all"}' |
    "$quad" run "$dir/alternating.quad" --trace - --policy deferred --verify --quiet |
    grep -q 'max_restore=1071 .*verified=yes'
"$quad" explain "$dir/mixed.quad" | grep -q 'evidence sample2 high(%span) -> second timing=before rights=observe'
"$quad" run "$dir/mixed.quad" --trace "$dir/mixed.trace" --policy auto --verify >"$d/mixed"
grep -q '^@4 tick=1 .* total=7952 free=0 target=1 commands=b tuples=b -0 +a .*high=unknown left=unknown low=unknown right=unknown' "$d/mixed"
grep -q '^@7 tick=2 .* site=0 value=4294967057 .*commands=2 tuples=2' "$d/mixed"
grep -q '^@9 tick=3 .*commands=8 tuples=8 .*high=true left=true low=true right=true' "$d/mixed"
grep -q 'revisions=11 tick=4 .*verified=yes' "$d/mixed"
bad_port() {
    sed "$1" "$dir/mixed.quad" >"$d/port.quad"
    if "$quad" check "$d/port.quad" >"$d/error" 2>&1; then exit 1; fi
    grep -q "$2" "$d/error"
}
bad_port 's/%span",timing/%time",timing/' 'incompatible quantity kind'
bad_port 's/timing:"before"/timing:"after"/' 'expected timing before'
bad_port 's/rights:"observe"/rights:"choose"/' 'cannot grant choice rights'
bad_port 's/from:"low"/from:"left"/' 'coupled cycle'
bad_port 's/to:"second"/to:"first"/' 'multiple producers'
bad_port 's/from:"low"/from:"whole"/' 'stable at_least predicate'
sed '/^#Toggle:/,$d' "$dir/mixed.quad" >"$d/ports.quad"
printf 'set meter.x %%span 0 7\nstep\n' | "$quad" run "$d/ports.quad" --trace - --verify |
    grep -q 'commands=b tuples=b'
