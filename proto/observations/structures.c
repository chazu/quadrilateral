#include "check.h"

static const QfNode *instance(Front *f, const char *name)
{
    uint32_t i = qf_instance(f,name);
    CHECK(i != QF_BOTTOM);
    return f->insts.v[i].node;
}

/* Each digit of a pattern means false, true or unconstrained. */
static bool matches(int pattern, int row)
{
    for (int i=0; i<4; i++, pattern/=3, row/=2)
        if (pattern%3 != 2 && pattern%3 != row%2) return false;
    return true;
}

static bool compatible(Front *f, QfStore *out, const QfNode *a, const QfNode *b)
{
    return qf_unify(f->op,a,b,out,NULL) != NULL;
}

void structures(void)
{
    Buf src = {0};
    const char *values[] = {"false","true","bool"};
    for (int d=0; d<81; d++)
        qf_buf_printf(&src,"pattern%d: #Edge & {before:%s,input:%s,after:%s,event:%s}\n",
                      d,values[d/27],values[d/9%3],values[d/3%3],values[d%3]);
    for (int i=0; i<16; i++) {
        int d=27*(i>>3)+9*(i>>2&1)+3*(i>>1&1)+(i&1);
        qf_buf_printf(&src,"start%d: #Path & {first:pattern%d}\nend%d: #Path & {second:pattern%d}\n",i,d,i,d);
    }
    for (int i=0; i<4; i++)
        qf_buf_printf(&src,"ref%d: #Refinement & {fine:{position:%s,privateBit:%s}}\n",
                      i,values[i/2%2],values[i%2]);
    qf_buf_puts(&src,"zero: #Refinement & {coarse:{position:false}}\n"
                     "one: #Refinement & {coarse:{position:true}}\n"
                     "hold: #Hold\n");
    Front *f=load_source("proto/observations/contracts.quad",src.s);
    qf_buf_free(&src);
    QfStore *out=qf_store_new();
    char name[40];
    const QfNode *pattern[81], *row[16];
    for (int d=0; d<81; d++) {
        snprintf(name,sizeof name,"pattern%d",d);
        pattern[d]=instance(f,name);
    }
    for (int i=0; i<16; i++) {
        int index=0;
        for (int b=3; b>=0; b--) index=3*index+((i>>b)&1);
        row[i]=pattern[index];
        CHECK(compatible(f,out,instance(f,"hold"),row[i]) == (i/8 == i/2%2));
    }
    for (int i=0; i<16; i++) {
        snprintf(name,sizeof name,"start%d",i);
        const QfNode *start=instance(f,name);
        for (int j=0; j<16; j++) {
            snprintf(name,sizeof name,"end%d",j);
            CHECK(compatible(f,out,start,instance(f,name))==((i/2)%2==j/8));
        }
    }
    unsigned masks[81]={0};
    for (int d=0; d<81; d++) for (int i=0; i<16; i++) {
        bool ok=compatible(f,out,pattern[d],row[i]);
        CHECK(ok==matches(d,i));
        if (ok) masks[d] |= 1u<<i;
    }

    /* Union of ground structures, queried by the compiled match masks.
     * Compare to direct enumeration, without the unifier. */
    unsigned queries=0, exact=0;
    for (unsigned r=0; r<65536; r++) {
        bool one_pattern=false;
        for (int d=0; d<81; d++) {
            unsigned direct=0;
            for (int i=0; i<16; i++) if ((r & (1u<<i)) && matches(d,i)) direct |= 1u<<i;
            CHECK((r & masks[d])==direct);
            one_pattern |= r==masks[d];
            queries++;
        }
        exact += one_pattern;
    }
    CHECK(exact==81);
    for (int i=0; i<4; i++) {
        snprintf(name,sizeof name,"ref%d",i);
        for (int b=0; b<2; b++)
            CHECK(compatible(f,out,instance(f,name),instance(f,b ? "one":"zero")) == (i/2==b));
    }
    CHECK(compatible(f,out,instance(f,"deletion"),instance(f,"fact")));
    CHECK(!compatible(f,out,instance(f,"deletion"),instance(f,"insertion")));
    CHECK(!compatible(f,out,instance(f,"deletion"),instance(f,"other")));

    /* Generalization need only cover its operands. A lost correlation
     * admits two extra witnesses, even with Boolean fields. */
    const QfNode *g=qf_generalize(f->op,instance(f,"low"),instance(f,"high"),out);
    CHECK(g && compatible(f,out,g,instance(f,"low")) && compatible(f,out,g,instance(f,"high")));
    CHECK(compatible(f,out,g,instance(f,"both")) && compatible(f,out,g,instance(f,"neither")));
    printf("TFS: %u set queries agree, %u independent field patterns, generalized XOR admits 2 extra states\n",
           queries,exact);
    qf_store_free(out);
    qf_free(f);
}
