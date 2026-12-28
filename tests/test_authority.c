#include "plan_test.h"
#include "quad/authority.h"

void test_authority_strategy(void)
{
    QiRelation law={.registers=2,.commands=1};
    QiAuthority proof;
    unsigned winning=0;
    for (unsigned code=0; code<(1u<<18); code++) {
        for (unsigned i=0; i<6; i++) law.next[i/2][i%2]=(code>>(i*3))&7;
        unsigned region=0;
        for (unsigned mask=1; mask<8; mask++) {
            bool closed=true;
            for (unsigned x=0; x<3; x++) if (mask&(1u<<x)) {
                if (!(law.next[x][0]&mask) || !(law.next[x][1]&mask)) closed=false;
            }
            if (closed) region|=mask;
        }
        CHECK(!qa_strategy(&law,3,&proof));
        CHECK(proof.winning==region);
        for (unsigned i=0; i<3; i++) {
            if (region&(1u<<i)) {
                winning++;
                for (unsigned u=0; u<2; u++) CHECK((1u<<proof.choice[i][u])&region&law.next[i][u]);
            } else {
                unsigned targets=law.next[i][proof.defeating[i]];
                CHECK(proof.removed[i]>0);
                for (unsigned y=0; y<3; y++) if (targets&(1u<<y))
                    CHECK(proof.removed[y] && proof.removed[y]<proof.removed[i]);
            }
        }
    }
    CHECK(winning==499107);
    QIr *ir=t_fixture("tests/data/observe/guess.quad");
    if (!ir) return;
    const QiRelation *r=ir->relation;
    CHECK(r->authority && !r->authority->winning && r->authority->removed[2]==2);
    CHECK(qa_choose(r,2,1,NULL,NULL)==QW_EINAPPLICABLE);
    for (unsigned word=0; word<4096; word++) {
        uint64_t states=r->prior;
        for (unsigned i=0; i<12; i++) {
            QpProjection v;
            QpEvidence command={.command={(word>>i)&1,1}};
            CHECK(!qp_project(r,states,command,15,1,&v) && v.after);
            states=v.after;
        }
    }
    CHECK(!qa_strategy(r,1,&proof) && (proof.winning&r->prior));
    CHECK(qa_strategy(r,0,&proof)==QW_ETYPE);
    qi_free(ir);
    ir=t_fixture("tests/data/observe/authority.quad");
    if (!ir) return;
    unsigned choice;
    uint64_t permitted;
    CHECK(!qa_choose(ir->relation,2,0,&permitted,&choice) && choice==2 && permitted==4);
    CHECK(ir->relation->next[2][0]==5);
    qi_free(ir);
}

void test_authority_commit(void)
{
    QIr *ir=t_fixture("tests/data/observe/authority.quad");
    if (!ir) return;
    QaSession *s=NULL;
    CHECK(!qa_open(ir,1,NULL,&s));
    QpProjection possible;
    CHECK(!qp_project(ir->relation,ir->relation->prior,(QpEvidence){.command={0,1}},15,1,&possible));
    CHECK(possible.count==2 && possible.after==5);
    const QaFrame *f=NULL;
    CHECK(!qa_commit(s,0,&(QaCommand){.action=QA_START},1,&f));
    CHECK(f && f->revision==1 && f->live.lifetime==1 && f->live.state==2);
    uint64_t h=qw_hash(qa_world(s));
    uint32_t size;
    const QaRecord *rows=qa_history(s,&size);
    CHECK(size==1 && rows[0].state==2);
    QaCommand commands[32];
    for (unsigned i=0; i<32; i++) {
        commands[i]=(QaCommand){QA_STEP,0,true,0}; /* valid row, losing state */
        CHECK(qa_commit(s,1,commands,i+1,&f)==QW_ECONTRADICTION);
        CHECK(qa_history(s,&size)==rows && size==1 && qa_revision(s)==1);
        CHECK(qw_hash(qa_world(s))==h && !qw_now(qa_world(s)) && qa_verify(s));
        commands[i].expected=2;
    }
    CHECK(qa_commit(s,0,commands,32,&f)==QW_ETIME);
    CHECK(!qa_commit(s,1,commands,32,&f));
    CHECK(qa_revision(s)==2 && f->count==32 && f->time==32 && f->live.state==2 && qa_verify(s));
    QoValue value;
    CHECK(!qo_read(ir,qa_world(s),0,&value) && value.truth==QO_FALSE);
    CHECK(!qa_commit(s,2,&(QaCommand){.action=QA_STEP,.input=1},1,&f));
    CHECK(!qo_read(ir,qa_world(s),0,&value) && value.truth==QO_TRUE && qa_verify(s));
    qa_close(s);
    qi_free(ir);
    ir=t_fixture("tests/data/observe/guess.quad");
    if (!ir) return;
    CHECK(qa_open(ir,1,NULL,&s)==QW_EINAPPLICABLE && !s);
    qi_free(ir);
    ir=t_fixture("tests/data/observe/joint.quad");
    if (!ir) return;
    CHECK(qa_open(ir,1,NULL,&s)==QW_EOWNER && !s);
    qi_free(ir);
}

static void equal_log(const QaSession *s, const QaReader *r)
{
    uint32_t n,k;
    const QaRecord *a=qa_history(s,&n), *b=qa_replica_log(r,&k);
    CHECK(n==k);
    for (unsigned i=0; i<k && i<n; i++) {
        CHECK(a[i].command.action==b[i].command.action && a[i].command.input==b[i].command.input);
        CHECK(a[i].lifetime==b[i].lifetime && a[i].tick==b[i].tick);
        CHECK(a[i].state==b[i].state && a[i].answer==b[i].answer);
    }
}

void test_authority_restore(void)
{
    QIr *ir=t_fixture("tests/data/observe/authority.quad");
    if (!ir) return;
    QaSession *s=NULL;
    QaReader *r=qa_reader(ir->relation);
    CHECK(!qa_open(ir,1,NULL,&s) && r);
    const QaCommand start[]={{.action=QA_START},{.action=QA_STEP,.input=1},{.action=QA_END}};
    const QaFrame *f=NULL;
    CHECK(!qa_commit(s,0,start,1,&f));
    CHECK(!qa_apply(r,f) && !qa_mark(s));
    uint64_t initial=qw_hash(qa_world(s));
    CHECK(!qa_commit(s,1,start+2,1,&f) && !qa_apply(r,f));
    CHECK(!qa_commit(s,2,start,3,&f) && f->count==3 && !f->prior.lifetime && !f->live.lifetime);
    QaFrame bad=*f;
    QaChange corrupt[3];
    memcpy(corrupt,f->changes,sizeof corrupt);
    corrupt[2].add.state=1;
    bad.changes=corrupt;
    CHECK(qa_apply(r,&bad)==QW_ESNAPSHOT);
    CHECK(!qa_apply(r,f) && qa_apply(r,f)==QW_ETIME);
    equal_log(s,r);
    CHECK(!qa_restore(s,3,&f) && f->revision==4 && f->count==4 && f->time==0);
    CHECK(f->live.lifetime==1 && !qa_apply(r,f) && qw_hash(qa_world(s))==initial);
    CHECK(qa_commit(s,4,start,1,&f)==QW_ELIFE && qa_revision(s)==4);
    CHECK(!qa_commit(s,4,start+2,1,&f) && !qa_apply(r,f));
    CHECK(!qa_commit(s,5,start,2,&f) && !qa_apply(r,f) && f->live.lifetime==3);
    QwPhen subject;
    CHECK(!qw_find_phenomenon(qa_world(s),"owner",&subject) && qw_lifetime(qa_world(s),subject)==3);
    CHECK(qa_verify(s));
    equal_log(s,r);
    qa_reader_free(r); qa_close(s); qi_free(ir);
}

void test_authority_correct(void)
{
    QIr *ir=t_fixture("tests/data/observe/authority.quad");
    if (!ir) return;
    QaSession *s=NULL;
    QaReader *reader=qa_reader(ir->relation);
    const QaFrame *f=NULL;
    CHECK(!qa_open(ir,4,NULL,&s));
    QaCommand start={.action=QA_START};
    CHECK(!qa_commit(s,0,&start,1,&f) && !qa_apply(reader,f) && !qa_mark(s));
    uint64_t hash=qw_hash(qa_world(s));
    unsigned tested=0;
    for (unsigned i=0; i<32; i++) {
        QaCommand commands[12];
        for (unsigned j=0; j<12; j++) commands[j]=(QaCommand){.action=QA_STEP,.input=(i+j)%2};
        CHECK(!qa_commit(s,qa_revision(s),commands,12,&f) && !qa_apply(reader,f));
        for (unsigned j=0; j<12; j++) {
            commands[j].input^=1;
            CHECK(!qa_correct(s,qa_revision(s),j+2,commands[j],&f));
            CHECK(f->count==12-j && !qa_apply(reader,f) && qa_verify(s));
            uint32_t n;
            const QaRecord *rows=qa_history(s,&n);
            unsigned value=0;
            for (unsigned k=0; k<12; k++) {
                value^=commands[k].input;
                CHECK(rows[k+1].state==value+2 && rows[k+1].answer==value);
            }
            equal_log(s,reader);
            tested++;
        }
        CHECK(!qa_restore(s,qa_revision(s),&f) && !qa_apply(reader,f) && qw_hash(qa_world(s))==hash);
    }
    CHECK(tested==384);
    QaCommand sequence[]={{.action=QA_STEP,.input=1},{QA_STEP,0,true,3}};
    CHECK(!qa_commit(s,qa_revision(s),sequence,2,&f) && !qa_apply(reader,f));
    uint64_t before=qw_hash(qa_world(s)), rev=qa_revision(s);
    QaCommand flip={.action=QA_STEP,.input=0};
    CHECK(qa_correct(s,rev,2,flip,&f)==QW_ECONTRADICTION);
    CHECK(qa_correct(s,rev-1,2,flip,&f)==QW_ETIME);
    CHECK(qa_correct(s,rev,1,flip,&f)==QW_ENAME);
    CHECK(qa_revision(s)==rev && qw_hash(qa_world(s))==before && qa_verify(s));
    CHECK(!qa_correct(s,rev,3,flip,&f) && !qa_apply(reader,f));
    CHECK(!qa_restore(s,qa_revision(s),&f) && !qa_apply(reader,f) && qw_hash(qa_world(s))==hash);
    qa_close(s);
    qa_reader_free(reader);
    qi_free(ir);
}

void test_authority_observations(void)
{
    QIr *ir=t_fixture("tests/data/observe/transaction.quad");
    if (!ir) return;
    QaReader *r=qa_reader(ir->relation);
    QaSession *s=NULL;
    CHECK(!qa_open(ir,1,NULL,&s));
    if (!s) { qi_free(ir); qa_reader_free(r); return; }
    unsigned reach=qrel_find(ir->relations,"reach"), next=qrel_find(ir->relations,"previous");
    unsigned ac=qrel_key(ir->relations,"a","c"),bc=qrel_key(ir->relations,"b","c");
    unsigned event=qo_find(ir,"contact");
    const QaFrame *f=NULL;
    QaCommand start[]={{.action=QA_START},{.action=QA_STEP,.input=1}};
    CHECK(!qa_commit(s,0,start,2,&f) && !qa_apply(r,f));
    CHECK(qo_support(qa_observations(r),reach,ac)==1 && qo_support(qa_observations(r),next,bc)==1);
    const QoValue *forecast=qo_at(qa_observations(r),event);
    QtPermit token=forecast->event.permit;
    CHECK(forecast->kind==QO_EVENT && qt_valid(qa_world(s),&token));
    CHECK(!qa_mark(s));
    uint64_t hash=qw_hash(qa_world(s));
    QaCommand bad[]={{QA_STEP,1,false,0},{QA_STEP,0,true,3}};
    CHECK(qa_commit(s,1,bad,2,&f)==QW_ECONTRADICTION && qa_revision(s)==1);
    CHECK(qw_hash(qa_world(s))==hash && qt_valid(qa_world(s),&token) && qp_steps(qa_evidence(s))==1);
    CHECK(qo_support(qa_observations(r),reach,ac)==1 && qo_support(qa_observations(r),next,bc)==1);
    QaCommand hold={.action=QA_STEP};
    CHECK(!qa_commit(s,1,&hold,1,&f) && !qa_apply(r,f) && qa_verify(s));
    CHECK(!qo_support(qa_observations(r),next,bc));
    token=qo_at(qa_observations(r),event)->event.permit;
    CHECK(!qa_correct(s,2,2,hold,&f));
    CHECK(f->joint.remove==8 && f->joint.add==4 && f->observations.rebranch);
    CHECK(!qa_apply(r,f) && qa_verify(s) && !qt_valid(qa_world(s),&token));
    CHECK(!qo_support(qa_observations(r),reach,ac) && !qo_support(qa_observations(r),next,bc));
    CHECK(qt_valid(qa_world(s),&qo_at(qa_observations(r),event)->event.permit));
    QpEvent first;
    CHECK(!qp_event(qa_evidence(s),1,0,&first) && first.data.command.value==0);
    CHECK(!qa_restore(s,3,&f) && !qa_apply(r,f) && qa_verify(s));
    CHECK(qw_hash(qa_world(s))==hash && qp_steps(qa_evidence(s))==1);
    CHECK(qo_support(qa_observations(r),reach,ac)==1 && qo_support(qa_observations(r),next,bc)==1);
    CHECK(!qa_commit(s,4,&hold,1,&f) && !qa_apply(r,f) && !qo_support(qa_observations(r),next,bc));
    qa_close(s); qa_reader_free(r); qi_free(ir);
}
