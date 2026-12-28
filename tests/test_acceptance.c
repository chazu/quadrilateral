#include "plan_test.h"
#include "quad/authority.h"

/* The fault changes an interval only at the late scheduled input.
 * A check of overlapping endpoints would miss this fault. */
static bool damage;
static void relay(const QkTable *t)
{
    for (unsigned i=0; i<t->n; i++) {
        QDecIv x=t->in[0][i];
        if (damage && !qd_is_inf(x.hi) && qd_cmp(x.lo,x.hi)) x=qd_point(x.hi);
        t->out[1][i]=x;
    }
}

static QIr *combined(const QiOptions *opt)
{
    const char *names[]={"tests/data/observe/acceptance.quad","operation.quad"};
    FILE *fp=fopen(names[0],"rb");
    CHECK(fp!=NULL);
    if (!fp) return NULL;
    char src[32768];
    size_t n=fread(src,1,sizeof src-1,fp);
    CHECK(!ferror(fp) && feof(fp));
    fclose(fp);
    src[n]=0;
    const char *text[]={src,
        "#Relay:#Phenomenon & {raw:%count,input:%count @derived,output:%count @derived\n"
        " prepare:.input == .raw, same:.output == .input, evaluator:\"test.relay\"}\n"
        "relay:#Relay & {raw:0}\n"
        "positive:#Observe & {path:\"relay.output\",mode:\"at_least\",kind:\"%count\",threshold:%count & 2}\n"
        "pulse:#CommitInput & {at:3,path:\"relay.raw\",value:%count & >=1 & <=3}\n"
        "off:#CommitInput & {at:6,path:\"relay.raw\",value:%count & 0}\n"};
    char *error=NULL;
    QIr *ir=qi_compile(names,text,2,opt,&error);
    if (!ir) fprintf(stderr,"%s",error);
    CHECK(ir && ir->nops==1 && ir->ops[0].observed && !ir->ops[0].why);
    free(error);
    return ir;
}

static void same_view(const QoFrame *a, const QoFrame *b)
{
    CHECK(a->lineage==b->lineage && a->time==b->time && a->revision==b->revision);
    CHECK(a->count==b->count && a->previous==b->previous && a->snapshot==b->snapshot && a->rebranch==b->rebranch);
    for (unsigned i=0; i<a->count && i<b->count; i++) {
        const QoChange *x=a->changes+i, *y=b->changes+i;
        CHECK(x->field==y->field && qo_equal(x->remove,y->remove) && qo_equal(x->add,y->add));
    }
    CHECK(a->relations.step==b->relations.step && a->relations.count==b->relations.count);
    for (unsigned i=0; i<a->relations.count && i<b->relations.count; i++) {
        QrelChange x=a->relations.changes[i], y=b->relations.changes[i];
        CHECK(x.table==y.table && x.key==y.key && x.delta==y.delta);
    }
}

static void check_readers(const QIr *ir, const QoReplica *a, const QoReplica *b)
{
    CHECK(qo_revision(a)==qo_revision(b));
    for (unsigned i=0; i<ir->nobservations; i++) CHECK(qo_equal(*qo_at(a,i),*qo_at(b,i)));
    for (unsigned i=0; i<ir->relations->tables; i++) for (unsigned j=0; j<ir->relations->keys; j++)
        CHECK(qo_support(a,i,j)==qo_support(b,i,j));
}

static void check_physical(const QIr *ir, const QWorld *w, const QoReplica *reader)
{
    int64_t t=qw_now(w);
    bool small=t>=2 && t<5;
    CHECK(!strcmp(qo_at(reader,qo_find(ir,"active"))->name,small ? "small":"wide"));
    CHECK(qo_at(reader,qo_find(ir,"bound"))->truth==(small ? QO_FALSE:QO_TRUE));
    CHECK(qw_get(w,"store.wide.amount").lo==(small ? 0:17));
    CHECK(qw_get(w,"store.small.amount").lo==(small ? 17:0));
    unsigned truth=t<2 || t>=7 ? QO_FALSE : t<4 ? QO_UNKNOWN : QO_TRUE;
    CHECK(qo_at(reader,qo_find(ir,"threshold"))->truth==truth);
    CHECK(qo_at(reader,qo_find(ir,"positive"))->truth==(t>=3 && t<6 ? QO_UNKNOWN : QO_FALSE));
    QtRecord expired;
    if (t>=3) CHECK(qt_record(w,0,1,&expired)==QW_ETIME);
    if (t) CHECK(!qt_record(w,0,t,&expired) && expired.time==t);
    QtPermit permit;
    CHECK(!qt_latest(w,0,&permit) && qt_valid(w,&permit));
    CHECK(permit.end==(t<7 ? t+1 : t+8));
}

void test_integrated_replay(void)
{
    const QkSlot slots[]={{"input",QK_IN,"",0,{Q_NINF,Q_INF}},{"output",QK_OUT,"",0,{Q_NINF,Q_INF}}};
    const char *laws[]={"same"};
    const QkOperation op={.name="relay",.slots=slots,.nslots=2,.laws=laws,.nlaws=1,.rates=relay};
    QkKernel k={.abi_version=QK_ABI_VERSION,.size=sizeof k,.qr_version=QR_VERSION,.name="test",
                .flags=QK_RATES|QK_STATELESS|QK_ISOLATED,.ops=&op,.nops=1};
    const QkKernel *kernels[]={&k};
    QiOptions opt={.kernels=kernels,.nkernels=1};
    QIr *ir=combined(&opt);
    if (!ir) return;
    QaSession *s[3]={0};
    QaReader *r[3]={0};
    k.flags&=~QK_ISOLATED;
    CHECK(qa_open(ir,3,&opt,s)==QW_EKERNEL && !s[0]);
    k.flags|=QK_ISOLATED;
    for (unsigned i=0; i<3; i++) {
        opt.laws_only=i==0;
        opt.check_operations=i==2;
        CHECK(!qa_open(ir,3,&opt,s+i));
        r[i]=qa_reader(ir->relation);
        CHECK(r[i]!=NULL);
    }
    QoStream *streams[]={qo_subscribe(ir,2,2),qo_subscribe(ir,2,2)};
    qo_force_scan(streams[0],true);
    QoReplica *readers[]={qo_replica(ir,2),qo_replica(ir,2)};
    QoReplica *lagging=qo_replica(ir,2);
    bool *demand=calloc(ir->nobservations,sizeof *demand);
    CHECK(demand && lagging);
    QtPermit first={0};
    for (unsigned j=0; j<23; j++) {
        const QaFrame *f[3]={0};
        for (unsigned i=0; i<3; i++) {
            QaCommand cmd={.action=j ? QA_STEP : QA_START,.input=j%2};
            const QWorld *w=qa_world(s[i]);
            uint64_t hash=qw_hash(w);
            if (j==2) {
                CHECK(!qa_mark(s[i]));
                QaCommand batch[]={{.action=QA_STEP,.input=1},{.action=QA_STEP}};
                if (i==2) {
                    damage=true;
                    CHECK(qa_commit(s[i],j,batch,2,f+i)==QW_EKERNEL);
                    damage=false;
                    CHECK(qa_world(s[i])==w && qw_hash(w)==hash && qa_revision(s[i])==j);
                }
                batch[1].check=true;
                batch[1].expected=0;
                CHECK(qa_commit(s[i],j,batch,2,f+i)==QW_ECONTRADICTION);
                CHECK(qa_world(s[i])==w && qw_hash(w)==hash && qa_revision(s[i])==j);
            }
            QwStatus st;
            if (j==9) st=qa_correct(s[i],j,3,(QaCommand){.action=QA_STEP,.input=1},f+i);
            else if (j==12) st=qa_restore(s[i],j,f+i);
            else if (!j) st=qa_commit(s[i],j,&cmd,1,f+i);
            else {
                QtPermit current;
                CHECK(!qt_latest(w,0,&current));
                if (j==1) first=current;
                if (j>1) {
                    CHECK(qa_commit_if(s[i],j,&first,cmd,f+i)==QW_EINAPPLICABLE);
                    CHECK(qa_world(s[i])==w && qw_hash(w)==hash && qa_revision(s[i])==j);
                }
                st=qa_commit_if(s[i],j,&current,cmd,f+i);
            }
            CHECK(st==QW_OK);
            if (st) goto done;
            CHECK(!qa_apply(r[i],f[i]) && qa_verify(s[i]));
            check_physical(ir,qa_world(s[i]),qa_observations(r[i]));
            if (i) {
                CHECK(qw_hash(qa_world(s[0]))==qw_hash(qa_world(s[i])));
                CHECK(f[i]->count==f[0]->count && f[0]->live.state==f[i]->live.state);
                same_view(&f[0]->observations,&f[i]->observations);
                check_readers(ir,qa_observations(r[0]),qa_observations(r[i]));
            }
        }
        const QWorld *w=qa_world(s[1]);
        for (unsigned k=0; k<ir->nobservations; k++) demand[k]=(k+j)%4!=0;
        for (unsigned all=0; all<2; all++) {
            const QoFrame *a,*b;
            CHECK(!qo_sample(streams[0],w,all ? NULL : demand,&a) && !qo_apply(readers[0],a));
            CHECK(!qo_sample(streams[1],w,all ? NULL : demand,&b) && !qo_apply(readers[1],b));
            same_view(a,b);
            check_readers(ir,readers[0],readers[1]);
            if (all && j%3==2) {
                const QoFrame *snapshot;
                CHECK(!qo_follow(streams[1],lagging,&snapshot) && snapshot && snapshot->snapshot);
                CHECK(!qo_apply(lagging,snapshot));
                check_readers(ir,readers[1],lagging);
            }
        }
    }
done:
    for (unsigned i=0; i<3; i++) { qa_reader_free(r[i]); qa_close(s[i]); }
    for (unsigned i=0; i<2; i++) { qo_unsubscribe(streams[i]); qo_release(readers[i]); }
    qo_release(lagging);
    free(demand);
    qi_free(ir);
}
