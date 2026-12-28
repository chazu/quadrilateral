#include "plan_test.h"
#include "observe/symbolic.h"

/* The finite reference computes the truth table directly from the
 * eight coefficients, without using any symbolic arithmetic. */
static unsigned image(unsigned code, unsigned noise, unsigned set, bool step,
                      unsigned command, unsigned sensor, unsigned reading)
{
    unsigned candidates=step ? 0 : set;
    if (step) for (unsigned x=0; x<4; x++) if (set&(1u<<x)) {
        for (unsigned u=0; u<2; u++) if (command==QX_UNKNOWN || command==u) {
            unsigned a=x+4*u+8;
            unsigned y=__builtin_parity(a&code)+2*__builtin_parity(a&(code>>4));
            candidates|=(1u<<y)|(1u<<(y^noise));
        }
    }
    if (reading!=QX_UNKNOWN) for (unsigned y=0; y<4; y++)
        if ((unsigned)__builtin_parity(y&sensor)!=reading) candidates&=~(1u<<y);
    return candidates;
}

/* Visit every reachable belief, including repeated non-advancing
 * readings. Compare every edge, refusal, target and singleton. */
static void enumerate(const QiAffine *a, unsigned code, unsigned noise)
{
    QxBelief beliefs[16];
    CHECK(!qx_begin(a,&beliefs[15]));
    unsigned todo=1u<<15, seen=todo;
    while (todo) {
        unsigned set=__builtin_ctz(todo);
        todo&=todo-1;
        for (unsigned e=0; e<12; e++) {
            bool step=e<9;
            unsigned cmd=step ? e/3 : QX_UNKNOWN, read=e%3;
            unsigned next=image(code,noise,set,step,cmd,a->reading,read);
            QxBelief b=beliefs[set];
            QwStatus st=qx_update(a,&b,step,cmd,read);
            CHECK(st==(next ? QW_OK : QW_ECONTRADICTION));
            if (!next) {
                CHECK(b.step==beliefs[set].step && b.revision==beliefs[set].revision &&
                      b.point==beliefs[set].point && b.diff.n==beliefs[set].diff.n);
                continue;
            }
            CHECK(b.step==beliefs[set].step+step && b.revision==beliefs[set].revision+1);
            CHECK((1u<<b.diff.n)==(unsigned)__builtin_popcount(next));
            unsigned mask=0;
            for (unsigned y=0; y<4; y++) {
                CHECK(qx_contains(&b,y)==!!(next&(1u<<y)));
                if (next&(1u<<y)) mask|=1u<<__builtin_parity(y&a->target);
            }
            CHECK(qx_target(a,&b)==(mask==3 ? QX_UNKNOWN : mask-1));
            if (!(seen&(1u<<next))) {
                beliefs[next]=b;
                seen|=1u<<next;
                todo|=1u<<next;
            }
        }
    }
}

/* Start from all indistinguishable pairs. Propagate each endpoint
 * independently subject to common reported commands and readings. */
static unsigned horizon(unsigned code, unsigned noise, unsigned sensor, unsigned target, unsigned policy)
{
    unsigned eligible=0, bad=0, edges[16]={0};
    for (unsigned p=0; p<16; p++) {
        unsigned x=p/4, y=p%4;
        if ((policy&2) && __builtin_parity((x^y)&sensor)) continue;
        eligible|=1u<<p;
        if (target==4 ? x!=y : __builtin_parity((x^y)&target)) bad|=1u<<p;
        for (unsigned u=0; u<2; u++) {
            unsigned cmd=(policy&1) ? u : QX_UNKNOWN;
            unsigned left=image(code,noise,1u<<x,true,cmd,sensor,QX_UNKNOWN);
            unsigned right=image(code,noise,1u<<y,true,cmd,sensor,QX_UNKNOWN);
            for (unsigned i=0; i<4; i++) if (left&(1u<<i)) edges[p]|=right<<(4*i);
        }
    }
    unsigned set=eligible;
    for (unsigned h=0; h<=16; h++) {
        if (!(set&bad)) return h;
        unsigned next=0;
        for (unsigned p=0; p<16; p++) if (set&(1u<<p)) next|=edges[p];
        next&=eligible;
        if (set==next) return QX_NEVER;
        set=next;
    }
    CHECK(false);
    return QX_NEVER;
}

void test_affine_family(void)
{
    unsigned solved=0;
    for (unsigned code=0; code<256; code++) for (unsigned noise=0; noise<4; noise++) {
        QiAffine a={.width=2};
        const unsigned input[]={0,1,QX_DRIVE,QX_BIAS};
        for (unsigned j=0; j<4; j++) a.column[input[j]]=((code>>j)&1)+2*((code>>(j+4))&1);
        if (noise) a.choices.v[a.choices.n++]=noise;
        for (unsigned sensor=0; sensor<4; sensor++) for (unsigned target=0; target<=4; target++) {
            a.reading=sensor;
            a.target=target;
            if (target<4) enumerate(&a,code,noise);
            for (unsigned m=0; m<4; m++) {
                unsigned h=qx_horizon(&a,m&1,m&2,target==4);
                CHECK(h==horizon(code,noise,sensor,target,m));
                solved+=h!=QX_NEVER;
            }
        }
    }
    CHECK(solved==32600);
}

void test_affine_source(void)
{
    const char *src=
        "#Law:#Phenomenon & {command:bool, reading:bool, target:bool,\n"
        "x0:bool,x1:bool,x2:bool, y0:bool,y1:bool,y2:bool\n"
        "read:.reading == !.x1, ask:.target == .x0\n"
        "share:.y0 == ((.y1 && !.y2) || (!.y1 && .y2))}\n"
        "joint:#Law\n#Other:#Phenomenon & {flag:bool}\nother:#Other\nrun:#AffinePlan & {law:\"joint\"}\n";
    QIr *ir=t_program(src);
    if (!ir) return;
    const QiAffine *a=ir->affine;
    CHECK(a && a->choices.n==2 && a->width==3);
    QxBelief b;
    QxDual d={0};
    CHECK(!qx_begin(a,&b));
    for (unsigned i=0; i<8; i++) {
        CHECK(!qx_update(a,&b,true,i%3,QX_UNKNOWN));
        CHECK(qx_verify(&d,a,true,i%3,QX_UNKNOWN,&b,QW_OK));
        for (unsigned x=0; x<8; x++) CHECK(qx_contains(&b,x)==!__builtin_parity(x));
    }
    CHECK(!qx_update(a,&b,false,QX_UNKNOWN,1));
    CHECK(qx_verify(&d,a,false,QX_UNKNOWN,1,&b,QW_OK));
    CHECK(qx_contains(&b,0) && qx_contains(&b,5) && b.diff.n==1);
    QxBelief before=b;
    CHECK(qx_update(a,&b,false,QX_UNKNOWN,0)==QW_ECONTRADICTION);
    CHECK(qx_verify(&d,a,false,QX_UNKNOWN,0,&b,QW_ECONTRADICTION));
    CHECK(b.step==before.step && b.revision==before.revision && b.point==before.point);
    CHECK(!qx_update(a,&b,true,0,0) && qx_verify(&d,a,true,0,0,&b,QW_OK));
    qi_free(ir);
}

void test_affine_chain(void)
{
    QIr *ir=t_fixture("tests/data/observe/chain.quad");
    if (!ir) return;
    const QiAffine *a=ir->affine;
    CHECK(a && a->width==32 && ir->nprops>32);
    CHECK(qx_horizon(a,true,false,true)==QX_NEVER && qx_horizon(a,false,true,true)==QX_NEVER);
    CHECK(qx_horizon(a,true,true,false)==16 && qx_horizon(a,true,true,true)==31);
    uint64_t seed=11;
    for (unsigned omit=0; omit<=47; omit++) {
        uint32_t state=t_rand(&seed);
        QxBelief b;
        QxDual dual={0};
        CHECK(!qx_begin(a,&b));
        for (unsigned t=0; t<=31; t++) {
            unsigned cmd=t ? t_rand(&seed)&1 : QX_UNKNOWN;
            if (t) state=((state>>1)&0x7fff7fffU)|(cmd<<15)|(((state^(state>>16))&1)<<31);
            unsigned reading=(state>>16)&1;
            if (omit && omit==t) cmd=QX_UNKNOWN;
            if (omit>31 && t==omit-16) reading=QX_UNKNOWN;
            CHECK(!qx_update(a,&b,t!=0,cmd,reading));
            CHECK(qx_verify(&dual,a,t!=0,cmd,reading,&b,QW_OK));
            CHECK(qx_contains(&b,state));
            if (!omit) {
                CHECK(qx_target(a,&b)==(t<16 ? QX_UNKNOWN : state&1));
                CHECK(b.diff.n==31-t);
            }
        }
        CHECK(b.diff.n==(omit ? 1u : 0u));
    }
    qi_free(ir);
}
