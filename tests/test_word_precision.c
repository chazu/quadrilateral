#include "plan_test.h"
#include "observe/word.h"

static uint32_t direct(unsigned code,uint32_t x,uint32_t u)
{
    uint32_t result=0;
    for (unsigned j=0;j<4;j++,code>>=2)
        result=result*x+(code&3)+u*((code>>8)&3);
    return result;
}

/* Independent reference for two or four bits. Keep only distinct
 * pairs, since the update is deterministic for a common input. */
static unsigned exact_small(unsigned code,unsigned width)
{
    unsigned n=1u<<width;
    CHECK(n<=16);
    uint8_t table[16][16];
    unsigned pairs[16]={0};
    for (unsigned x=0;x<n;x++) {
        pairs[x]=((1u<<n)-1)^(1u<<x);
        for (unsigned u=0;u<n;u++) table[x][u]=direct(code,x,u)&(n-1);
    }
    for (unsigned t=1;;t++) {
        unsigned next[16]={0};
        bool any=false;
        for (unsigned x=0;x<n;x++) for (unsigned y=0;y<n;y++)
            if (pairs[x]&(1u<<y)) for (unsigned u=0;u<n;u++) {
                unsigned a=table[x][u], b=table[y][u];
                if (a!=b) { next[a]|=1u<<b; any=true; }
            }
        if (!any) return t;
        if (!memcmp(next,pairs,sizeof pairs)) return 0;
        memcpy(pairs,next,sizeof pairs);
    }
}

void test_word_precision(void)
{
    bool full=getenv("QUAD_WORD_SWEEP")!=NULL;
    unsigned count=full ? 65536 : 256;
    unsigned persistent=0, over=0, tight=0;
    for (unsigned k=0; k<count; k++) {
        unsigned code=full ? k : (k*40503u+91)&65535;
        char src[1024];
        snprintf(src,sizeof src,
            "#Cubic:#Word32 & {tap:#Tap & {offset:0}, x:.tap.value\n"
            " law:.next == ((%u*.x+%u)*.x+%u)*.x+%u+.drive*(((%u*.x+%u)*.x+%u)*.x+%u)}\n"
            "c:#Cubic\np:#WordPlan & {law:\"c\",sites:4,history:32}\n",
            code&3,(code>>2)&3,(code>>4)&3,(code>>6)&3,(code>>8)&3,(code>>10)&3,(code>>12)&3,code>>14);
        QIr *ir=t_program(src);
        if (!ir) return;
        const QiWord *l=ir->word;
        unsigned h=exact_small(code,2);
        CHECK(l && l->bound<=63 && !!h==!!l->bound);
        CHECK((l->recovery==QX_PERSISTENT)==!h);
        CHECK((l->recovery==QX_SHORT)==(l->bound>32));
        CHECK((l->recovery==QX_SUFFICIENT)==(h && l->bound<=32));
        if (l->deps) CHECK(h==qx_scalar_bound(l,2));
        if (!h) persistent++;
        else {
            unsigned h4=exact_small(code,4), cap=l->deps ? qx_scalar_bound(l,4) : 1;
            CHECK(h4 && h4<=cap && cap<=7);
            tight+=cap==h4;
            over+=l->bound>32;
        }
        uint32_t v[NEXT]={0}, x=code*2933197u, u=code*125903u;
        v[QX_RADIUS]=x;
        v[DRIVE]=u;
        CHECK(qx_evaluate(&l->step,v,-1)==direct(code,x,u));
        qi_free(ir);
    }
    if (full) {
        CHECK(persistent==61952 && over==768 && tight==3536);
        printf("Production word sweep %u persistent=%u short=%u tight4=%u\n",count,persistent,over,tight);
    }
}
