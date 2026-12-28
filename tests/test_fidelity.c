#include "plan_test.h"
#include "quad/fidelity.h"

/* Group the possible endpoints by actual input words. Ignore their
 * ordering. The six unequal pairs give a cutoff for two-bit laws. */
static unsigned direct_depth(const QiRelation *r, unsigned keep)
{
    uint32_t family=1u<<15;
    for (unsigned h=0; h<=6; h++) {
        uint32_t images=0;
        bool unique=true;
        for (unsigned group=1; group<16; group++) if (family&(1u<<group)) {
            unsigned values=0, x=0, y=0;
            for (unsigned i=0; i<4; i++) if (group&(1u<<i)) {
                unsigned code=1u<<(i&keep);
                if (values&code) unique=false;
                values|=code;
                x|=r->next[i][0];
                y|=r->next[i][1];
            }
            images|=(1u<<x)|(1u<<y);
        }
        if (unique) return h;
        family=images;
    }
    return QP_PERSISTENT;
}

void test_fidelity_finite(void)
{
    QiRelation r={.registers=2,.commands=1,.prior=1,.outputs=2,.total=true,.deterministic=true,
                  .proof_budget=16,.history=6,.value={0,1,2,3}};
    unsigned unstable=0,finite=0,persistent=0;
    for (unsigned code=0; code<65536; code++) {
        for (unsigned x=0; x<4; x++) for (unsigned u=0; u<2; u++)
            r.next[x][u]=1u<<((code>>(4*x+2*u))&3);
        for (unsigned keep=0; keep<4; keep++) {
            QpCertificate q;
            CHECK(!qp_certify(&r,keep,0,&q) && q.fields==keep);
            bool stable=true;
            for (unsigned x=0; x<4; x++) for (unsigned y=0; y<4; y++) if ((x&keep)==(y&keep))
                for (unsigned u=0; u<2; u++) {
                    unsigned a=code>>(4*x+2*u), b=code>>(4*y+2*u);
                    if ((a^b)&keep) stable=false;
                }
            if (!stable) {
                CHECK(q.refused && q.left!=q.right);
                CHECK(((q.left^q.right)&keep)==0);
                CHECK(((__builtin_ctzll(r.next[q.left][q.command])^
                        __builtin_ctzll(r.next[q.right][q.command]))&keep)!=0);
                unstable++;
            } else {
                unsigned expected=direct_depth(&r,keep);
                CHECK(q.depth==expected);
                if (expected==QP_PERSISTENT) { CHECK(q.refused); persistent++; }
                else { CHECK(!q.refused); finite++; }
            }
        }
    }
    CHECK(unstable==122880 && finite==68720 && persistent==70544);
    QIr *ir=t_fixture("tests/data/observe/fidelity.quad");
    if (!ir) return;
    const QiRelation *law=ir->relation;
    CHECK(law->fidelity->count==6);
    unsigned coarse=qp_representation(law,"coarse");
    CHECK(coarse!=QI_NONE && law->fidelity->items[coarse].proof.depth==3);
    qi_free(ir);
}

static unsigned route_paths(const QpSchedule *s, unsigned word, unsigned length)
{
    unsigned result=0;
    for (unsigned start=0; start<4; start++) for (unsigned last=0; last<2; last++)
        for (unsigned age=1; age<=s->dwell; age++) {
            unsigned x=start, mode=last, run=age;
            if (!(s->allowed&(1u<<mode))) continue;
            bool valid=true;
            for (unsigned j=0; j<length; j++) {
                unsigned next=(word>>j)&1;
                if (!(s->allowed&(1u<<next)) || (next!=mode && run<s->dwell)) { valid=false; break; }
                if (mode!=next) { x=s->map[next][x]; run=0; }
                mode=next;
                run++;
                x=mode ? (x>>1)&1 : (x&1)*2;
            }
            if (valid) result|=1u<<x;
        }
    return result;
}

void test_fidelity_schedules(void)
{
    QIr *ir=t_fixture("tests/data/observe/regimes.quad");
    if (!ir) return;
    const QiRelation *r=ir->relation;
    const QiFidelity *f=r->fidelity;
    CHECK(f->checks==7);
    for (unsigned i=0; i<f->checks; i++) {
        const QpSchedule *s=f->schedule+i;
        unsigned first=QP_PERSISTENT;
        for (unsigned h=0; h<=8; h++) {
            unsigned possible=0;
            bool ambiguous=false;
            for (unsigned word=0; word<(1u<<h); word++) {
                uint64_t actual=0;
                unsigned truth=route_paths(s,word,h);
                possible|=truth;
                if (s->recorded) {
                    QpBits inputs[8];
                    for (unsigned j=0; j<h; j++) inputs[j]=(QpBits){(word>>j)&1,1};
                    QwStatus st=qp_schedule_image(r,s,(QpBits){0},inputs,h,&actual);
                    CHECK(st==(truth ? QW_OK : QW_ECONTRADICTION) && actual==truth);
                    ambiguous|=!!(truth&(truth-1));
                }
            }
            if (!s->recorded) {
                QpBits inputs[8]={{0}};
                uint64_t actual;
                CHECK(!qp_schedule_image(r,s,(QpBits){0},inputs,h,&actual) && actual==possible);
                ambiguous=!!(possible&(possible-1));
            }
            if (!ambiguous && first>h) first=h;
        }
        CHECK(s->depth==first);
    }
    qi_free(ir);
    ir=t_fixture("tests/data/observe/counts.quad");
    if (!ir) return;
    QpSchedule plan={.command=0,.allowed=3,.dwell=1,.recorded=true};
    for (unsigned i=0; i<4; i++) plan.map[0][i]=plan.map[1][i]=i;
    unsigned h;
    CHECK(!qp_schedule_bound(ir->relation,&plan,&h) && h==1);
    plan.recorded=false;
    CHECK(!qp_schedule_bound(ir->relation,&plan,&h) && h==QP_PERSISTENT);
    QpBits inputs[]={{0,2}};
    uint64_t set=0;
    CHECK(!qp_schedule_image(ir->relation,&plan,(QpBits){0},inputs,1,&set) && set==3);
    plan.keep=1;
    CHECK(!qp_schedule_image(ir->relation,&plan,(QpBits){1,1},inputs,1,&set) && set==2);
    qi_free(ir);
}

static QIr *variant(const char *old, const char *replacement)
{
    FILE *f=fopen("tests/data/observe/models.quad","rb");
    CHECK(f!=NULL);
    if (!f) return NULL;
    char src[4096];
    size_t n=fread(src,1,sizeof src-1,f);
    fclose(f);
    src[n]=0;
    char *pos=strstr(src,old);
    if (!pos || n+strlen(replacement)>=sizeof src) { CHECK(false); return NULL; }
    memmove(pos+strlen(replacement),pos+strlen(old),strlen(pos+strlen(old))+1);
    memcpy(pos,replacement,strlen(replacement));
    return t_program(src);
}

static void check_world(const QIr *ir, const QpMonitor *m, unsigned x, bool reduced, int64_t tick)
{
    const QWorld *w=qp_world(m);
    CHECK(w && qw_now(w)==tick);
    QwPhen owner=ir->relation->fidelity->owner;
    CHECK(!strcmp(qw_active_model(w,owner),reduced ? "small":"wide"));
    CHECK(qw_get(w,"store.wide.amount").lo==(reduced ? 0:17));
    CHECK(qw_get(w,"store.small.amount").lo==(reduced ? 17:0));
    CHECK(qw_get_set(w,"store.wide.a")== (reduced ? 3 : 1u<<(x&1)));
    CHECK(qw_get_set(w,"store.wide.b")== (reduced ? 3 : 1u<<((x>>1)&1)));
    CHECK(qw_get_set(w,"store.wide.c")== (reduced ? 3 : 1u<<(x>>2)));
    CHECK(qw_get_set(w,"store.small.c")== (reduced ? 1u<<(x>>2) : 3));
    QoValue v;
    CHECK(!qo_read(ir,w,qo_find(ir,"port"),&v) && v.truth==(1u<<(x>>2)));
    CHECK(!qo_read(ir,w,qo_find(ir,"binding"),&v) &&
          !strcmp(v.name,reduced ? "store.small.output":"store.wide.output"));
    uint64_t actual;
    CHECK(!qp_state(m,0,&actual) && actual==(1u<<x));
}

void test_fidelity_world(void)
{
    QIr *ir=t_fixture("tests/data/observe/models.quad");
    if (!ir) return;
    QpOptions opt={.policy=QP_FIDELITY};
    QpMonitor *m=NULL,*full=NULL;
    CHECK(!qp_open_with(ir,3,&opt,&m) && !qp_open_with(ir,4,&opt,&full));
    if (!m || !full) { qp_close(m); qp_close(full); qi_free(ir); return; }
    QoStream *watch=qo_subscribe(ir,1,2);
    QoReplica *reader=qo_replica(ir,1);
    const QoFrame *frame;
    CHECK(!qo_sample(watch,qp_world(m),NULL,&frame) && !qo_apply(reader,frame));
    const QpFrame *a,*b;
    QpSelection sub={.all=true,.fields=1};
    CHECK(!qp_select(m,&sub,&a) && !qp_select(full,&sub,&b));
    unsigned x=4;
    QpCheckpoint *saved=NULL;
    unsigned initial=0;
    for (unsigned t=1; t<=100; t++) {
        CHECK(!qp_switch(m,"thin",&a) && !a->count && a->time==t-1);
        CHECK(!qo_sample(watch,qp_world(m),NULL,&frame) && !qo_apply(reader,frame));
        CHECK(!strcmp(qo_at(reader,qo_find(ir,"active"))->name,"small"));
        check_world(ir,m,x,true,t-1);
        unsigned cmd=(t*t/3)&1;
        QpInput in={.time=t,.base.command={cmd,1}};
        CHECK(!qp_advance(m,&in,&a) && !qp_advance(full,&in,&b));
        x=(x>>1)|(cmd<<2);
        check_world(ir,m,x,true,t);
        check_world(ir,full,x,false,t);
        CHECK(qp_view(m,NULL)[0].tuples==qp_view(full,NULL)[0].tuples);
        if (t==7) { CHECK(!qp_checkpoint(m,&saved)); initial=x; }
        CHECK(!qp_switch(m,"full",&a) && !a->count && a->time==t && a->restored==1);
        check_world(ir,m,x,false,t);
        CHECK(!qo_sample(watch,qp_world(m),NULL,&frame) && !qo_apply(reader,frame));
        CHECK(!strcmp(qo_at(reader,qo_find(ir,"active"))->name,"wide"));
    }
    CHECK(!qp_restore(&m,saved,&a));
    check_world(ir,m,initial,true,7);
    CHECK(!qo_sample(watch,qp_world(m),NULL,&frame) && frame->snapshot && !qo_apply(reader,frame));
    CHECK(!qp_switch(m,"full",&a));
    check_world(ir,m,initial,false,7);
    CHECK(!qp_switch(m,"thin",&a));
    check_world(ir,m,initial,true,7);
    CHECK(!qp_switch(m,"full",&a));
    CHECK(!qp_select(m,&(QpSelection){.all=true,.fields=3},&a));
    CHECK(qp_switch(m,"thin",&a)==QW_EINAPPLICABLE);
    CHECK(qp_advance(m,&(QpInput){.time=8},&a)==QW_EINAPPLICABLE);
    check_world(ir,m,initial,false,7);
    qp_forget(saved);
    qo_release(reader); qo_unsubscribe(watch);
    qp_close(full); qp_close(m); qi_free(ir);

    for (unsigned fault=0; fault<2; fault++) {
        ir=fault ? variant("history:3","history:2") : variant("native.transfer","native.project");
        if (!ir) return;
        CHECK(!qp_open_with(ir,3,&opt,&m));
        if (!m) { qi_free(ir); return; }
        CHECK(!qp_select(m,&sub,&a));
        uint64_t hash=qw_hash(qp_world(m)), rev=a->revision;
        CHECK(qp_switch(m,"thin",&a)==(fault ? QW_EINAPPLICABLE : QW_ESTOCK));
        CHECK(qw_hash(qp_world(m))==hash && a->revision==rev && qp_steps(qp_history(m))==0);
        check_world(ir,m,4,false,0);
        qp_close(m); qi_free(ir);
    }
}

void test_fidelity_selection(void)
{
    QIr *ir=t_fixture("tests/data/observe/models.quad");
    if (!ir) return;
    const QpFrame *f=NULL;
    for (unsigned limited=0; limited<2; limited++) {
        QpOptions opt={.policy=QP_AUTO,.promotion_limit=limited ? 24 : 25};
        QpMonitor *m=NULL;
        CHECK(!qp_open_with(ir,1,&opt,&m));
        QpSelection demand={.all=true,.fields=1};
        CHECK(!qp_select(m,&demand,&f));
        CHECK(!strcmp(qp_active(m)->name,limited?"full":"thin"));
        if (limited) CHECK(!strcmp(f->reason,"promotion-budget"));
        unsigned x=4;
        for (unsigned i=1; i<=32; i++) {
            demand.fields=i%2 ? 3 : 1;
            CHECK(!qp_select(m,&demand,&f) && f->map_work<=opt.promotion_limit);
            CHECK(!qp_advance(m,&(QpInput){.time=i,.base.command={i%2,1}},&f));
            x=(x>>1)|((i%2)<<2);
            check_world(ir,m,x,!limited && !(i%2),i);
        }
        qp_close(m);
    }
    qi_free(ir);
    ir=variant("cost:1,owner","cost:1,when:\"newest\",owner");
    if (!ir) return;
    QpMonitor *m=NULL;
    CHECK(!qp_open_with(ir,1,&(QpOptions){.policy=QP_AUTO},&m));
    CHECK(!qp_select(m,&(QpSelection){.all=true,.fields=1},&f));
    CHECK(!strcmp(qp_active(m)->name,"thin"));
    CHECK(!qp_advance(m,&(QpInput){.time=1,.base.command={0,1}},&f));
    CHECK(!strcmp(f->reason,"guard-expired"));
    check_world(ir,m,2,false,1);
    qp_close(m); qi_free(ir);
    ir=variant("native.transfer","native.project");
    if (!ir) return;
    CHECK(!qp_open_with(ir,1,&(QpOptions){.policy=QP_AUTO},&m));
    CHECK(!qp_select(m,&(QpSelection){.all=true,.fields=1},&f) && !strcmp(f->reason,"map-refused"));
    check_world(ir,m,4,false,0);
    qp_close(m); qi_free(ir);
}
