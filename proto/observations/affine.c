#include "history.h"
#include "linear.h"
static uint64_t bit(unsigned i) { return UINT64_C(1)<<i; }

static bool compile(const char *extra,Affine *a)
{
    Front *f=load_source("proto/observations/affine.quad",extra);
    QIr *ir=qf_elaborate(f,NULL);
    if (!ir) diagnostics(f);
    CHECK(ir);
    bool ok=qa_lower(ir,a);
    qi_free(ir);
    qf_free(f);
    return ok;
}

static unsigned verify(const Affine *a,const Law *l,unsigned h,Belief b,unsigned set)
{
    unsigned count=0;
    for (unsigned o=0;o<=OMIT;o++) {
        Belief current=b;
        qa_observe(a,&current,o);
        unsigned fine=0,answers=0;
        for (unsigned x=0;x<STATES;x++) {
            bool matches=(set&(1u<<x)) && (o==OMIT || o==l->reading[x]);
            CHECK(matches==(!current.impossible && !qa_reduce(&current.diff,x^current.point)));
            if (matches) {
                fine|=1u<<x;
                answers|=1u<<((x>>1)&1);
            }
        }
        CHECK(current.impossible==!fine);
        CHECK(qa_known(a,&current,true)==(fine && !(fine&(fine-1))));
        CHECK(qa_known(a,&current,false)==(answers && !(answers&(answers-1))));
        if (qa_known(a,&current,false)) CHECK(answers==(1u<<qa_read_bit(a->target,current.point)));
        count++;
        if (!h) continue;
        for (unsigned u=0;u<=OMIT;u++) {
            unsigned next=0;
            for (unsigned x=0;x<STATES;x++) if (fine&(1u<<x))
                for (unsigned j=0;j<2;j++) if (u==OMIT || u==j) next|=l->post[x][j];
            Belief advanced=current;
            qa_step(a,&advanced,u);
            count+=verify(a,l,h-1,advanced,next);
        }
    }
    return count;
}

static unsigned compare(const char *type,const Law *l)
{
    Affine a;
    char src[80];
    snprintf(src,sizeof src,"trial: #%s\n",type);
    CHECK(compile(src,&a) && a.n==3);
    for (unsigned x=0;x<STATES;x++) for (unsigned u=0;u<2;u++) {
        Belief b={.point=x};
        qa_step(&a,&b,u);
        for (unsigned y=0;y<STATES;y++)
            CHECK(!qa_reduce(&b.diff,y^b.point)==!!(l->post[x][u]&(1u<<y)));
    }
    return verify(&a,l,4,qa_initial(3),255);
}

/* Couple a delay of m commands to a rotating block of m coordinates.
 * Only the first rotating coordinate is observed. */
static Affine coupled(unsigned m)
{
    Buf s={0};
    qf_buf_puts(&s,"#Chain: #Profile & {\n");
    for (unsigned i=0;i<2*m;i++) qf_buf_printf(&s,"x%u: bool, y%u: bool\n",i,i);
    for (unsigned i=0;i<2*m-1;i++) {
        if (i==m-1) qf_buf_printf(&s,"move%u: .y%u == .command\n",i,i);
        else qf_buf_printf(&s,"move%u: .y%u == .x%u\n",i,i,i+1);
    }
    qf_buf_printf(&s,"mix: .y%u == ((.x%u && !.x0) || (!.x%u && .x0))\n",2*m-1,m,m);
    qf_buf_printf(&s,"read: .reading == .x%u\nask: .target == .x0\n}\ntrial: #Chain\n",m);
    Affine a;
    CHECK(compile(s.s,&a) && a.n==2*m);
    qf_buf_free(&s);
    return a;
}

/* Compare symbolic horizons with explicit pairs for every two-bit affine
 * dynamics, linear sensor and linear target. A shared noise bit can enter
 * any subset of outputs. It is independent on the two paths. */
static unsigned pairs(unsigned code,unsigned noise,unsigned reading,unsigned target,
                      bool recorded,bool sensed)
{
    unsigned eligible=0,bad=0,edges[16]={0};
    for (unsigned p=0;p<16;p++) {
        unsigned x=p/4,y=p%4;
        if (sensed && __builtin_parity((x^y)&reading)) continue;
        eligible|=1u<<p;
        if (target==4 ? x!=y:__builtin_parity((x^y)&target)) bad|=1u<<p;
        for (unsigned u=0;u<2;u++) for (unsigned v=0;v<2;v++) {
            if (recorded && u!=v) continue;
            unsigned a=x+4*u+8,b=y+4*v+8;
            unsigned i=__builtin_parity(a&code)+2*__builtin_parity(a&(code>>4));
            unsigned j=__builtin_parity(b&code)+2*__builtin_parity(b&(code>>4));
            for (unsigned c=0;c<2;c++) for (unsigned d=0;d<2;d++)
                edges[p]|=1u<<(4*(i^(noise*c))+(j^(noise*d)));
        }
    }
    unsigned set=eligible;
    for (unsigned h=0;h<=16;h++) {
        if (!(set&bad)) return h;
        unsigned next=0;
        for (unsigned p=0;p<16;p++) if (set&(1u<<p)) next|=edges[p];
        next&=eligible;
        if (set==next) return NEVER;
        set=next;
    }
    CHECK(0);
    return NEVER;
}

static void family(void)
{
    unsigned checks=0, solved=0;
    for (unsigned code=0;code<256;code++) for (unsigned noise=0;noise<4;noise++) {
        Affine a={.n=2};
        const unsigned input[]={0,1,DRIVE,BIAS};
        for (unsigned j=0;j<4;j++) a.column[input[j]]=((code>>j)&1)+2*((code>>(j+4))&1);
        if (noise) a.noise.v[a.noise.n++]=noise;
        for (unsigned reading=0;reading<4;reading++) for (unsigned target=0;target<=4;target++) {
            a.reading=reading;
            a.target=target;
            for (unsigned m=0;m<4;m++) {
                unsigned h=qa_horizon(&a,m&1,m&2,target==4);
                CHECK(h==pairs(code,noise,reading,target,m&1,m&2));
                checks++;
                solved+=h!=NEVER;
            }
        }
    }
    printf("Affine: %u/%u finite horizons in the two-bit family\n",solved,checks);
}

/* At the earliest horizon, erase each purchased field separately.
 * Give the observer every other field, including the early readings. */
static void necessity(const Affine *a,unsigned m,unsigned h)
{
    for (unsigned missing=1;missing<=h+m;missing++) {
        Belief b=qa_initial(a->n);
        qa_observe(a,&b,0);
        for (unsigned t=1;t<=h;t++) {
            qa_step(a,&b,missing==t ? OMIT:0);
            if (missing<=h || t!=m+(missing-h-1)) qa_observe(a,&b,0);
        }
        CHECK(!b.impossible && b.diff.n==1);
    }
}

static void scale(unsigned m)
{
    CHECK(m && m<=WIDTH/2);
    Affine a=coupled(m);
    unsigned h=qa_horizon(&a,true,true,true);
    CHECK(qa_horizon(&a,true,false,true)==NEVER && qa_horizon(&a,false,true,true)==NEVER);
    CHECK(qa_horizon(&a,true,false,false)==m && h==2*m-1);
    necessity(&a,m,h);
    uint64_t mask=bit(m)-1;
    unsigned checked=0;
    for (unsigned seed=0;seed<32;seed++) {
        uint64_t x=UINT64_C(131879)*(seed+3)&mask, y=UINT64_C(721899)*(seed+5)&mask;
        Belief b=qa_initial(2*m);
        for (unsigned t=0;t<=2*h;t++) {
            if (t) {
                unsigned u=(t*3967+seed*4271)>>5&1;
                qa_step(&a,&b,u);
                y=(y>>1)|(((x^y)&1)<<(m-1));
                x=(x>>1)|((uint64_t)u<<(m-1));
            }
            /* Ignore even the available early readings. */
            if (t>=m) qa_observe(&a,&b,y&1);
            CHECK(!b.impossible && qa_known(&a,&b,true)==(t>=h));
            CHECK(qa_known(&a,&b,false)==(t>=m));
            if (t>=m) CHECK(qa_read_bit(a.target,b.point)==(x&1));
            if (t>=h) { CHECK(b.point==(x|(y<<m))); checked++; }
        }
    }
    printf("Affine: %u state bits, target=%u full=%u checked=%u\n",2*m,m,h,checked);
}

void affine(const Law *mixed,const Law *shift,const Law *toggle,const Law *branch)
{
    Affine a;
    CHECK(!compile("trial: #Coupled",&a));
    CHECK(!compile("trial: #Partial",&a));
    CHECK(!compile("trial: #Invalid",&a));
    Law shared={.n=8};
    for (unsigned x=0;x<8;x++) {
        shared.reading[x]=x&1;
        for (unsigned u=0;u<2;u++) shared.post[x][u]=0x14u<<((x>>1)&1);
    }
    unsigned logs=compare("Shared",&shared);
    logs+=compare("Exchange",branch);
    logs+=compare("Toggle",toggle);
    logs+=compare("Mixed",mixed);
    logs+=compare("Shift",shift);
    printf("Affine: %u complete and partial logs, including inconsistent evidence\n",logs);
    family();
    for (unsigned m=1;m<=16;m*=2) scale(m);
    scale(30);
}

/* Generate all linear maps of two hidden inputs into three coordinates.
 * The old visible coordinate does not enter any equation. */
void switch_laws(unsigned law[64][4])
{
    const char *rhs[]={"(.x0 && !.x0)",".x0",".x1",
                       "((.x0 && !.x1) || (!.x0 && .x1))"};
    for (unsigned i=0;i<64;i++) {
        Buf b={0};
        qf_buf_puts(&b,"#Move: #Profile & {x0: bool,x1: bool,x2: bool,y0: bool,y1: bool,y2: bool\n"
                       "sense: .reading == .x2\nrequest: .target == .x0\n");
        for (unsigned j=0;j<3;j++)
            qf_buf_printf(&b,"move%u: .y%u == %s\n",j,j,rhs[((i>>j)&1)+2*((i>>(j+3))&1)]);
        qf_buf_puts(&b,"}\ntrial: #Move");
        Affine a;
        CHECK(compile(b.s,&a) && a.reading==4 && a.column[2]==0 && a.column[BIAS]==0 && !a.noise.n);
        for (unsigned x=0;x<4;x++) {
            law[i][x]=(unsigned)qa_image(&a,x);
            CHECK(law[i][x]==(((x&1) ? i&7:0)^((x&2) ? i>>3:0)));
        }
        qf_buf_free(&b);
    }
}
