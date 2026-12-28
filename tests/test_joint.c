#include "plan_test.h"

void test_joint_projection(void)
{
    QIr *ir = t_fixture("tests/data/observe/joint.quad");
    if (!ir) return;
    const QiRelation *r = ir->relation;
    CHECK(r && r->rows == 16 && r->total && !r->deterministic);
    for (unsigned before = 0; before < 16; before++)
        for (unsigned after = 0; after < 16; after++)
            for (unsigned k = 0; k < 3; k++) for (unsigned fields = 0; fields < 4; fields++) {
                QpEvidence e = {.command={k==1,k!=2}};
                QpProjection got, expect = {0};
                for (unsigned x = 0; x < 4; x++) for (unsigned y = 0; y < 4; y++) {
                    if (!(before & (1u<<x)) || !(after & (1u<<y))) continue;
                    unsigned u = (y&1) ^ (y>>1);
                    if (k != 2 && u != k) continue;
                    expect.count++;
                    expect.before |= 1u<<x;
                    expect.after |= 1u<<y;
                    expect.commands |= 1u<<u;
                    expect.answers |= 1u<<(y&fields);
                }
                CHECK(qp_project(r,before,e,after,fields,&got) == QW_OK);
                CHECK(got.before == expect.before && got.after == expect.after);
                CHECK(got.commands == expect.commands && got.count == expect.count);
                CHECK(got.answers == expect.answers);
            }
    qi_free(ir);

    ir = t_fixture("tests/data/observe/impossible.quad");
    if (!ir) return;
    QWorld *w = NULL;
    CHECK(qi_instantiate(ir, 3, NULL, &w, NULL) == QW_OK && qw_run(w, 0) == QW_OK);
    CHECK(qw_get_set(w, "odd.a") == 3);
    QpProjection empty;
    CHECK(qp_project(ir->relation,3,(QpEvidence){0},3,1,&empty) == QW_OK);
    CHECK(!empty.count && !empty.answers && !empty.commands);
    qw_free(w);
    qi_free(ir);
}

void test_joint_stream(void)
{
    QIr *ir = t_fixture("tests/data/observe/joint.quad");
    if (!ir) return;
    QpMonitor *m=qp_open(ir,11);
    QpReplica *replica=qp_replica(ir->relation,11);
    uint32_t lane=17;
    QpSelection v={.fields=3,.count=1,.lanes=&lane};
    const QpFrame *f;
    CHECK(m && replica);
    CHECK(!qp_select(m,&v,&f) && !qp_apply(replica,f) && qp_tuples(replica,lane)==15);
    for (unsigned t=1; t<=48; t++) {
        QpInput in={.time=t, .base.command={t&1,1}};
        CHECK(!qp_advance(m,&in,&f) && !qp_apply(replica,f));
        CHECK(qp_tuples(replica,lane)==(t%2 ? 6u:9u));
        for (unsigned j=1; j<=2; j++) {
            v.fields=j;
            CHECK(!qp_select(m,&v,&f) && !qp_apply(replica,f));
            CHECK(f->time==t && qp_tuples(replica,lane)==(j==1 ? 3u:5u));
            CHECK(qp_apply(replica,f)!=QW_OK);
        }
        v.fields=3;
        CHECK(!qp_select(m,&v,&f) && !qp_apply(replica,f));
        CHECK(f->time==t && qp_tuples(replica,lane)==(t%2 ? 6u:9u));
    }
    qp_close(m); qp_release(replica); qi_free(ir);
    ir=t_fixture("tests/data/observe/history.quad");
    if (!ir) return;
    m=qp_open(ir,7);
    replica=qp_replica(ir->relation,7);
    v=(QpSelection){.fields=1,.all=true};
    CHECK(!qp_select(m,&v,&f) && !qp_apply(replica,f));
    for (unsigned t=1; t<=32; t++) {
        QpOverride last={130,{{1,1},{1-t%2,1}}};
        QpInput in={.time=2*t,.base={{1,1},{t%2,1}},.count=1,.overrides=&last};
        uint64_t old=f->revision;
        CHECK(qp_advance(m,&in,&f)==QW_ECONTRADICTION);
        CHECK(f->revision==old && qp_steps(qp_history(m))==t-1);
        last.data.reading.value=t%2;
        CHECK(!qp_advance(m,&in,&f) && !qp_apply(replica,f));
        for (unsigned i=0; i<131; i++) CHECK(qp_tuples(replica,i)==(1u<<(t%2)));
    }
    qp_close(m); qp_release(replica); qi_free(ir);
}

static unsigned replay(unsigned steps, const QpBits *reading, unsigned *history)
{
    unsigned xs=1;
    history[0]=xs;
    for (unsigned i=1; i<=steps; i++) {
        unsigned next=0;
        for (unsigned x=0; x<2; x++) if (xs & (1u<<x)) {
            for (unsigned u=0; u<2; u++) if (i%4==1 || u==(i&1)) {
                unsigned y=x^u;
                if (!reading[i].known || reading[i].value==y) next |= 1u<<y;
            }
        }
        history[i]=xs=next;
    }
    return xs;
}

void test_joint_corrections(void)
{
    QIr *ir=t_fixture("tests/data/observe/history.quad");
    if (!ir) return;
    QpMonitor *m=qp_open(ir,19);
    QpReplica *v=qp_replica(ir->relation,19);
    const QpFrame *f;
    uint32_t last=130;
    QpSelection demand={.fields=1,.count=1,.lanes=&last};
    CHECK(!qp_select(m,&demand,&f) && !qp_apply(v,f));
    QpBits observations[81]={{0}};
    unsigned old[81]={1}, candidate[81];
    unsigned refused=0, later=0;
    for (unsigned i=1; i<=80; i++) {
        QpInput in={.time=i*5, .base.command={i%4==1 ? 0 : (i&1), i%4!=1}};
        CHECK(!qp_advance(m,&in,&f) && !qp_apply(v,f));
        CHECK(replay(i,observations,old)==qp_tuples(v,last));
        if (i>3) {
            uint64_t prev=f->revision;
            CHECK(qp_correct(m,i-3,last,(QpBits){0},&f)==QW_ETIME && f->revision==prev);
        }
        for (unsigned delay=0; delay<3 && delay<i; delay++) {
            unsigned step=i-delay;
            for (unsigned pass=0; pass<4; pass++) {
                QpBits saved=observations[step];
                observations[step]=(QpBits){pass==1 || (pass==3 && (step&1)),pass!=2};
                unsigned ys=replay(i,observations,candidate);
                uint64_t rev=f->revision;
                QwStatus st=qp_correct(m,step,last,observations[step],&f);
                if (!ys) {
                    observations[step]=saved;
                    refused++;
                    CHECK(st==QW_ECONTRADICTION && rev==f->revision);
                    CHECK(qp_tuples(v,last)==old[i]);
                    continue;
                }
                CHECK(!st && f->revision==rev+1 && f->step==i && f->time==5*i && !qp_apply(v,f));
                CHECK(qp_tuples(v,last)==ys);
                unsigned n=0;
                for (unsigned j=step; j<=i; j++) {
                    uint64_t states;
                    CHECK(!qp_recall(m,j,last,&states) && states==candidate[j]);
                    if (candidate[j]==old[j]) continue;
                    CHECK(n<f->corrections);
                    if (n>=f->corrections) continue;
                    QpRevision d=f->revised[n++];
                    CHECK(d.step==j && d.time==5*j && d.delta.lane==last);
                    CHECK(d.delta.remove==(old[j]&~candidate[j]) && d.delta.add==(candidate[j]&~old[j]));
                    later+=j>step;
                }
                CHECK(n==f->corrections);
                memcpy(old,candidate,(i+1)*sizeof *old);
            }
        }
    }
    CHECK(refused && later);
    qp_close(m); qp_release(v); qi_free(ir);
}
