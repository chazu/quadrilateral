#include "projection.h"

static QIr *circuit(const char *source)
{
    Front *f=load_source("proto/interfaces/ports.quad",source);
    QIr *ir=qf_elaborate(f,NULL);
    if (!ir) diagnostics(f);
    CHECK(ir);
    qf_free(f);
    return ir;
}

static void declare(Buf *b,unsigned n)
{
    for (unsigned i=0;i<n;i++) qf_buf_printf(b,"s%02u: #Terminal\n",i);
}

static void connect(Buf *b,unsigned id,unsigned op,unsigned z,unsigned x,unsigned y)
{
    const char *name[]={"Copy","Invert","Both","Either"};
    qf_buf_printf(b,"c%03u: #%s & {z:s%02u.wire,x:s%02u.wire",id,name[op],z,x);
    if (op>=2) qf_buf_printf(b,",y:s%02u.wire",y);
    qf_buf_puts(b,"}\n");
}

static QIr *ring(unsigned code)
{
    Buf b={0};
    declare(&b,4);
    for (unsigned i=0;i<4;i++,code/=4) connect(&b,i,code%4,i,(i+3)%4,(i+1)%4);
    QIr *ir=circuit(b.s);
    qf_buf_free(&b);
    CHECK(ir->ncells==4 && ir->nprops==4);
    return ir;
}

/* The oracle uses the requested equations, independent of compiled cell
 * indices, IR operations, the solver and the projection circuit. */
static bool legal(unsigned code,unsigned v,const uint8_t *domains)
{
    for (unsigned i=0;i<4;i++,code/=4) {
        unsigned z=(v>>i)&1, x=(v>>((i+3)%4))&1, y=(v>>((i+1)%4))&1;
        unsigned expected[]={x,!x,x&y,x|y};
        if (z!=expected[code%4] || !(domains[i]&(1u<<z))) return false;
    }
    return true;
}

typedef struct {
    unsigned cases, impossible, missed, wide, correlations, supports;
} Counts;

static void check_ring(unsigned code,Counts *c)
{
    QIr *ir=ring(code);
    Projection *p=project(ir,3);
    CHECK(p);
    QWorld *w;
    WORLD(qi_instantiate(ir,0,NULL,&w,NULL));
    QNet *net=qw_net(w);
    QnCell cells[4];
    for (unsigned i=0;i<4;i++) {
        char path[32];
        snprintf(path,sizeof path,"s%02u.value",i);
        CHECK(!strcmp(path,ir->cells[i].path));
        WORLD(qw_find(w,path,&cells[i]));
    }
    for (unsigned k=0;k<81;k++) {
        uint8_t domains[4];
        for (unsigned i=0,d=k;i<4;i++,d/=3) {
            domains[i]=d%3+1;
            CHECK(qn_stage_set(net,cells[i],domains[i])==QN_OK);
        }
        CHECK(qn_begin_epoch(net)==QN_OK);
        QnStatus status=qn_propagate(net);
        CHECK(status==QN_OK || status==QN_CONTRADICTION);
        evaluate(p,domains);
        unsigned count[4]={0}, masks[4]={0}, rows=0;
        for (unsigned v=0;v<16;v++) if (legal(code,v,domains)) {
            count[v&3]++;
            rows|=1u<<(v&3);
            for (unsigned i=0;i<4;i++) masks[i]|=1u<<((v>>i)&1);
        }
        unsigned cross=0;
        for (unsigned j=0;j<4;j++) {
            Answer result=answer(p,j);
            CHECK(result.count==count[j]);
            if (result.count) CHECK(!(result.witness&3) && legal(code,j|result.witness,domains));
            if ((masks[0]&(1u<<(j%2))) && (masks[1]&(1u<<(j/2)))) cross|=1u<<j;
            c->supports+=result.count>1;
        }
        /* Every possible external test of the two boundary bits. */
        for (unsigned context=0;context<16;context++) {
            unsigned fine=0;
            uint64_t coarse=0;
            for (unsigned v=0;v<16;v++)
                if ((context&(1u<<(v&3))) && legal(code,v,domains)) fine++;
            for (unsigned j=0;j<4;j++) if (context&(1u<<j)) coarse+=answer(p,j).count;
            CHECK(fine==coarse);
        }
        c->cases++;
        c->correlations+=cross!=rows;
        c->impossible+=!rows;
        CHECK(!rows || status==QN_OK);
        if (status==QN_OK) {
            bool wide=false;
            for (unsigned i=0;i<4;i++) {
                unsigned mask=qn_get_set(net,cells[i]);
                CHECK(!(masks[i]&~mask));
                wide|=masks[i]!=mask;
            }
            c->missed+=!rows;
            c->wide+=rows && wide;
        }
    }
    release(p);
    qw_free(w);
    qi_free(ir);
}

static void boundaries(void)
{
    /* Two shared fields must be equated together. Combining both
     * constraints leaves no assignment. Each alone has full marginals. */
    const char *parts[]={
        "same: #Copy & {x:s00.wire,z:s01.wire}\n",
        "opposite: #Invert & {x:s00.wire,z:s01.wire}\n"
    };
    for (unsigned set=1;set<4;set++) {
        Buf b={0};
        declare(&b,2);
        for (unsigned i=0;i<2;i++) if (set&(1u<<i)) qf_buf_puts(&b,parts[i]);
        QIr *ir=circuit(b.s);
        Projection *p=project(ir,3);
        CHECK(p);
        evaluate(p,(uint8_t[]){3,3});
        unsigned rows=0;
        for (unsigned j=0;j<4;j++) if (answer(p,j).count) rows|=1u<<j;
        CHECK(rows==(set==1 ? 9u:set==2 ? 6u:0u));
        release(p);
        qi_free(ir);
        qf_buf_free(&b);
    }

    /* Two occurrences of a port are the same variable. */
    Buf b={0};
    declare(&b,2);
    connect(&b,0,2,1,0,0);
    QIr *alias=circuit(b.s);
    Projection *p=project(alias,0);
    CHECK(p);
    evaluate(p,(uint8_t[]){3,3});
    CHECK(answer(p,0).count==2);
    release(p);
    qi_free(alias);
    qf_buf_free(&b);

    /* A clique is wider than the table budget. Refuse this order even
     * though equality-specific rewriting could solve it cheaply. */
    Buf clique={0};
    declare(&clique,BAG+1);
    unsigned id=0;
    for (unsigned i=0;i<BAG+1;i++) for (unsigned j=0;j<i;j++)
        connect(&clique,id++,0,i,j,0);
    QIr *wide=circuit(clique.s);
    CHECK(!project(wide,0));
    qi_free(wide);
    qf_buf_free(&clique);
}

void composition(void)
{
    Counts c={0};
    for (unsigned code=0;code<256;code++) check_ring(code,&c);
    boundaries();
    CHECK(c.cases==20736 && c.impossible==15776 && c.missed==124);
    CHECK(c.wide==172 && c.correlations==128 && c.supports==32);
    printf("Composition: %u stores, impossible=%u missed=%u loose=%u correlated=%u multiple=%u\n",
           c.cases,c.impossible,c.missed,c.wide,c.correlations,c.supports);
}
