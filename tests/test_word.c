#include "plan_test.h"
#include "quad/word.h"

static QIr *program(const char *declaration, const char *equation, unsigned n, unsigned history, char **error)
{
    const char *name="ring.quad";
    char source[4096];
    snprintf(source,sizeof source,
        "#Law:#Word32 & {l:#Tap & {offset:-2}, r:#Tap & {offset:2}\n"
        " x:#Tap & {offset:0}, here:.x.value, %s\nlaw:%s}\n"
        "ring:#Law\nrun:#WordPlan & {law:\"ring\",sites:%u,history:%u,seed:4294967295}\n",
        declaration,equation,n,history);
    const char *text=source;
    return qi_compile(&name,&text,1,NULL,error);
}

static QIr *ring(const char *equation, unsigned n, unsigned history)
{
    char *error=NULL;
    QIr *ir=program("",equation,n,history,&error);
    if (!ir) fprintf(stderr,"%s",error);
    CHECK(ir!=NULL);
    free(error);
    return ir;
}

static void reject(const char *declaration, const char *equation, const char *why)
{
    char *err=NULL;
    QIr *ir=program(declaration,equation,5,64,&err);
    if (ir || !err || !strstr(err,why)) fprintf(stderr,"expected %s, got %s\n",why,err ? err : "no error");
    CHECK(!ir && err && strstr(err,why));
    if (ir) qi_free(ir);
    free(err);
}

void test_word_reference(void)
{
    for (unsigned n=3; n<=7; n++) {
        QIr *ir=ring(".drive + 8*(.l.value*.here+.here) == .next + 8*.here*.r.value",n,11);
        if (!ir) return;
        const QiWord *l=ir->word;
        CHECK(l && l->width==32 && l->wrapping && l->periodic && l->previous_taps && l->current_drive);
        CHECK(l->seed==UINT32_MAX && l->sites==n && l->reads==21 && l->length && l->history==11);
        QxSession *s=NULL;
        CHECK(!qx_open(ir,NULL,true,&s));
        const QxFrame *f;
        CHECK(!qx_request(s,&(QxRequest){.watch=QX_ALL},&f));
        uint32_t x[7],y[7];
        for (unsigned i=0; i<n; i++) {
            x[i]=UINT32_MAX+i;
            CHECK(f->all[i]==x[i]);
        }
        uint64_t seed=194;
        for (unsigned t=0; t<160; t++) {
            QxDrive u={t<2 ? 0u-t : (uint32_t)t_rand(&seed),t<2 ? 0u-t : (uint32_t)t_rand(&seed)};
            uint64_t h=qw_hash(qx_world(s));
            CHECK(qx_request(s,&(QxRequest){.advance=true,.watch=QX_POINT,.site=n},&f)==QW_ETYPE);
            CHECK(qw_hash(qx_world(s))==h && qw_now(qx_world(s))==t && f->revision==t+1);
            CHECK(!qx_request(s,&(QxRequest){.advance=true,.drive=u},&f));
            CHECK(f->work==n && f->step==t+1 && qw_now(qx_world(s))==t+1);
            for (unsigned i=0; i<n; i++) {
                uint32_t ref=0;
                y[i]=8*x[i]*(1+x[(n+i-2)%n]-x[(i+2)%n])+u.a*(i+1)+u.b;
                CHECK(!qx_reference(l,x,i,u,&ref));
                CHECK(ref==y[i] && f->all[i]==y[i]);
            }
            memcpy(x,y,n*sizeof *x);
        }
        qx_close(s);
        qi_free(ir);
    }
}

void test_word_errors(void)
{
    reject("",".next == .here / 2","unsupported word operator");
    reject("drive:9",".next == .drive","constrained role");
    reject("next:.here",".next == .drive","aliased roles");
    reject("second:.next == .here",".next == .drive","need one relation");
    reject("","2*.next == 2*.here","coefficient");
    reject("",".next == 2*.next*.here","implicit output");
    reject("",".next == 2m + .here","physical units");
    reject("temperature:%time & 1s",".next == .temperature","fixed %count");
    reject("input:#Tap & {offset:3}",".next == .input.value","unknown or distant tap");
}

void test_word_replay(void)
{
    const char *laws[]={
        ".next == 2*.here*(1+.l.value-.r.value)+.drive",
        ".next == 4*.l.value*.r.value+.drive",
        ".next == 8*.r.value+.drive+5"
    };
    const unsigned sites[]={3,4,5,19};
    unsigned revisions=0;
    for (unsigned j=0; j<3; j++) for (unsigned k=0; k<4; k++) {
        unsigned n=sites[k];
        QIr *ir=ring(laws[j],n,64);
        if (!ir) return;
        CHECK(ir->word->closed==(j!=1) && ir->word->recovery==QX_SUFFICIENT);
        QxSession *s[4]={0};
        for (unsigned i=0; i<4; i++) CHECK(!qx_open(ir,&(QpOptions){.policy=i},true,s+i));
        for (unsigned t=0; t<96; t++) for (unsigned advance=0; advance<2; advance++) {
            QxRequest q={.advance=advance};
            if (advance) q.drive=t%32<16 ? (QxDrive){UINT32_MAX,UINT32_MAX} : (QxDrive){t,t*79};
            else {
                q.watch=t%17==0 ? QX_ALL : t%11==0 ? QX_NONE : t%5==0 ? QX_TOTAL : QX_POINT;
                q.site=t%n;
            }
            const QxFrame *f[4]={0};
            for (unsigned i=0; i<4; i++) {
                CHECK(!qx_request(s[i],&q,&f[i]));
                if (!f[i]) break;
                CHECK(f[i]->revision==f[0]->revision && f[i]->step==t+advance);
                CHECK(f[i]->watch==f[0]->watch && f[i]->value==f[0]->value);
                if (f[i]->watch==QX_ALL) CHECK(!memcmp(f[i]->all,f[0]->all,n*sizeof(uint32_t)));
                if (f[i]->watch==QX_TOTAL) CHECK(f[i]->scans==((!i || j==1) ? n : 0));
                if (i==QP_DEFERRED && f[i]->watch==QX_POINT && j==2) CHECK(f[i]->work<=11);
                revisions++;
            }
        }
        for (unsigned i=0; i<4; i++) qx_close(s[i]);
        qi_free(ir);
    }
    CHECK(revisions==9216);
}

void test_word_proof(void)
{
    const char *law=".next == 2*.here+.drive*(.here*.here*.here+.here+1)";
    const QxFrame *f;
    for (unsigned depth=62; depth<=63; depth++) {
        QIr *ir=ring(law,17,depth);
        if (!ir) return;
        CHECK(ir->word->bound==63 && ir->word->recovery==(depth==63 ? QX_SUFFICIENT : QX_SHORT));
        QxSession *s=NULL;
        QpOptions options={.policy=QP_DEFERRED};
        if (depth==62) {
            CHECK(qx_open(ir,&options,true,&s)==QW_EINAPPLICABLE && !s);
            options.policy=QP_AUTO;
        }
        CHECK(!qx_open(ir,&options,true,&s));
        uint32_t x[17]={0},y[17]={1};
        for (unsigned t=0; t<128; t++) {
            QxRequest q={.advance=true,.drive={0,t%2}};
            CHECK(!qx_request(s,&q,&f));
            if (depth==62) CHECK(f->policy!=QP_DEFERRED);
            else CHECK(f->work==0);
            CHECK(!qx_reference(ir->word,x,0,q.drive,x));
            CHECK(!qx_reference(ir->word,y,0,q.drive,y));
            CHECK((x[0]==y[0])==(t>=62));
        }
        CHECK(!qx_request(s,&(QxRequest){.watch=QX_POINT},&f));
        CHECK(f->value==x[0] && f->work==(depth==63 ? 63 : 0));
        CHECK(!qx_request(s,&(QxRequest){.watch=QX_ALL},&f));
        CHECK(f->restored==(depth==63 ? 17*63 : 0));
        qx_close(s);
        qi_free(ir);
    }
    QIr *ir=ring(".next == .here+.drive",19,64);
    if (!ir) return;
    CHECK(ir->word->recovery==QX_PERSISTENT);
    qi_free(ir);
    ir=ring(".next == .l.value+.r.value",19,64);
    if (!ir) return;
    CHECK(ir->word->recovery==QX_UNPROVED);
    qi_free(ir);
    ir=ring(".next == .l.value+.drive-.l.value",19,1);
    if (!ir) return;
    CHECK(ir->word->reads && !ir->word->deps && ir->word->bound==1);
    QxSession *s;
    CHECK(!qx_open(ir,&(QpOptions){.policy=QP_AUTO,.promotion_limit=18},true,&s));
    CHECK(!qx_request(s,&(QxRequest){.advance=true},&f) && f->work==19);
    CHECK(!qx_request(s,&(QxRequest){.advance=true},&f) && f->policy==QP_INCREMENTAL && !f->work);
    qx_close(s);
    qi_free(ir);
}
