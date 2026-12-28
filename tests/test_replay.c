#include "plan_test.h"

static void compare_frames(const QpFrame *a, const QpFrame *b)
{
    CHECK(a->step==b->step && a->time==b->time && a->revision==b->revision);
    CHECK(a->fields==b->fields && a->old_fields==b->old_fields && a->count==b->count);
    for (uint32_t i=0; i<a->count && i<b->count; i++) {
        QpDelta left=a->changes[i],right=b->changes[i];
        CHECK(left.lane==right.lane && left.remove==right.remove && left.add==right.add);
    }
}

static void exercise(const char *fixture, QpPolicy mode)
{
    QIr *ir=t_fixture(fixture);
    if (!ir) return;
    const QiRelation *r=ir->relation;
    QpMonitor *cold=NULL,*full=qp_open(ir,1);
    QpOptions options={.policy=mode};
    CHECK(qp_open_with(ir,1,&options,&cold)==QW_OK);
    if (!cold || !full) { qp_close(cold); qp_close(full); qi_free(ir); return; }
    uint32_t x[1024]={0};
    CHECK(r->lanes<=1024);
    for (unsigned i=0; i<r->lanes; i++) x[i]=__builtin_ctzll(r->prior);
    uint64_t seed=137;
    uint32_t restored=0;
    bool released=false;
    QpOverride patches[1024];
    const QpFrame *a=NULL,*b=NULL;
    for (unsigned t=1; t<=120; t++) {
        if (t%8==1) {
            uint32_t lanes[]={0,r->lanes-1};
            QpSelection selection={.lanes=lanes,.fields=1+t%((1u<<r->outputs)-1)};
            if (t%32==1) selection.all=true;
            else selection.count=2;
            CHECK(qp_select(cold,&selection,&a)==QW_OK && qp_select(full,&selection,&b)==QW_OK);
            compare_frames(a,b);
        }
        QpInput in={.time=2*t,.overrides=patches};
        for (uint32_t i=0; i<r->lanes; i++) {
            unsigned u=t%5==0 || i>5 ? t%2 : t_rand(&seed)%2;
            uint64_t image=r->next[x[i]][u];
            x[i]=__builtin_ctzll(image);
            QpEvidence e={{u,1},{r->sensor[x[i]],(1u<<r->readings)-1}};
            if (t%19==0 && i==0) e.command=(QpBits){0};
            if (t%13==0 && i==r->lanes-1) e.reading=(QpBits){0};
            if (!i) in.base=e;
            if (t%9==0 || memcmp(&e,&in.base,sizeof e)) patches[in.count++]=(QpOverride){i,e};
        }
        CHECK(!qp_advance(cold,&in,&a) && !qp_advance(full,&in,&b));
        compare_frames(a,b);
        released|=!qp_storage(cold).live;
        restored+=a->promoted>0;
        uint32_t n=0;
        const QpRow *rows=qp_view(cold,&n);
        for (unsigned i=0; i<n; i++) {
            uint64_t states;
            CHECK(!qp_state(full,rows[i].lane,&states));
            CHECK(rows[i].tuples==qp_answers(r,states,a->fields));
        }
    }
    if (mode!=QP_INCREMENTAL) CHECK(released && restored);
    qp_close(cold);
    qp_close(full);
    qi_free(ir);
}

void test_replay_refinement(void)
{
    for (unsigned mode=QP_INCREMENTAL; mode<=QP_AUTO; mode++) {
        exercise("tests/data/observe/shift.quad",mode);
        exercise("tests/data/observe/rotation.quad",mode);
    }
    QIr *ir=t_fixture("tests/data/observe/shift.quad");
    if (!ir) return;
    QpMonitor *m=NULL;
    QpOptions opt={.policy=QP_DEFERRED};
    CHECK(!qp_open_with(ir,1,&opt,&m));
    const QpFrame *f;
    for (unsigned i=1; i<=8; i++) {
        QpInput in={.time=i,.base.command={i%2,1}};
        CHECK(!qp_advance(m,&in,&f) && qp_storage(m).live==0);
    }
    uint64_t state=0;
    CHECK(qp_state(m,0,&state)==QW_EINAPPLICABLE);
    CHECK(!qp_select(m,&(QpSelection){.all=true,.fields=3},&f) && f->count==1024);
    qp_close(m);
    qi_free(ir);
}

void test_replay_validation(void)
{
    QIr *ir=t_program(
        "#Bit:#Phenomenon & {x:bool, y:bool, u:bool, law:.y == ((.x && !.u)||(!.x && .u))}\n"
        "bit:#Bit\np:#Population & {lanes:130,history:1}\n"
        "x:#Register & {before:\"bit.x\",after:\"bit.y\",initial:false}\n"
        "u:#Command & {path:\"bit.u\"}\nr:#Reading & {path:\"bit.x\"}\n"
        "answer:#Observe & {path:\"bit.x\"}\n");
    if (!ir) return;
    QpMonitor *m=NULL;
    CHECK(qp_open_with(ir,2,&(QpOptions){.policy=QP_DEFERRED},&m)==QW_OK);
    if (!m) { qi_free(ir); return; }
    const QpFrame *f;
    for (unsigned i=1; i<=64; i++) {
        QpOverride patch={129,{{1,1},{!(i%2),1}}};
        QpInput input={.time=i, .base={{1,1},{i%2,1}},.count=1,.overrides=&patch};
        CHECK(qp_advance(m,&input,&f)==QW_ECONTRADICTION);
        CHECK(qp_steps(qp_history(m))==i-1 && !qp_storage(m).live);
        input.count=0;
        CHECK(!qp_advance(m,&input,&f) && f->revision==i);
    }
    qp_close(m);
    qi_free(ir);
}

void test_replay_checkpoint(void)
{
    QIr *ir=t_fixture("tests/data/observe/history.quad");
    if (!ir) return;
    QpRetention storage=qp_retention(ir->relation);
    CHECK(storage.replay==1 && storage.editable==3 && storage.prefix && storage.required==4);
    QpMonitor *m=qp_open(ir,14);
    QpReplica *v=qp_replica(ir->relation,14);
    const QpFrame *f;
    CHECK(!qp_select(m,&(QpSelection){.all=true,.fields=1},&f) && !qp_apply(v,f));
    for (unsigned j=1; j<=18; j++) {
        QpInput in={.time=j,.base.command={1,1}};
        CHECK(!qp_advance(m,&in,&f) && !qp_apply(v,f));
    }
    CHECK(qp_first(qp_history(m))==14);
    QpStorage cost=qp_storage(m);
    CHECK(cost.validation==131*sizeof(uint64_t) && cost.live==cost.validation);
    QpCheckpoint *p=NULL;
    CHECK(!qp_checkpoint(m,&p) && qp_checkpoint_bytes(p)>cost.validation);
    for (unsigned position=16; position<=18; position++) {
        for (unsigned j=19; j<=35; j++) {
            QpInput in={.time=j,.base.command={1,1}};
            CHECK(!qp_advance(m,&in,&f) && !qp_apply(v,f));
        }
        CHECK(!qp_restore(&m,p,&f) && f->restart && f->time==18 && qp_apply(v,f)==QW_OK);
        CHECK(qp_tuples(v,130)==1);
        CHECK(qp_correct(m,position,130,(QpBits){!(position%2),1},&f)==QW_ECONTRADICTION);
        CHECK(qp_correct(m,position,130,(QpBits){position%2,1},&f)==QW_OK && qp_apply(v,f)==QW_OK);
        QpEvent event;
        CHECK(qp_event(qp_history(m),position,130,&event)==QW_OK && event.data.reading.known);
    }
    QpMonitor *other=qp_open(ir,15);
    CHECK(qp_restore(&other,p,&f)==QW_ESNAPSHOT && qp_steps(qp_history(other))==0);
    qp_close(other);
    qp_forget(p); qp_release(v); qp_close(m);
    qi_free(ir);
    ir=t_fixture("tests/data/observe/shift.quad");
    if (!ir) return;
    CHECK(!qp_open_with(ir,1,&(QpOptions){.policy=QP_DEFERRED},&m));
    for (unsigned i=1; i<=20; i++) {
        QpInput in={.time=i,.base.command={i%2,1}};
        CHECK(!qp_advance(m,&in,&f));
    }
    CHECK(!qp_checkpoint(m,&p) && qp_checkpoint_bytes(p)<1024);
    CHECK(!qp_select(m,&(QpSelection){.all=true,.fields=3},&f));
    CHECK(!qp_restore(&m,p,&f) && f->count==1024 && !qp_storage(m).live);
    CHECK(!qp_select(m,&(QpSelection){.all=true,.fields=3},&f) && f->count==1024);
    qp_forget(p); qp_close(m);
    qi_free(ir);
}
