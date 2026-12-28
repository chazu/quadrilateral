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
