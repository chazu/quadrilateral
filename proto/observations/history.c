#include "history.h"

static unsigned bit(unsigned x) { return 1u<<x; }

static const QfNode *instance(Front *f,const char *name)
{
    uint32_t i=qf_instance(f,name);
    CHECK(i!=QF_BOTTOM && structural_only(f,&f->insts.v[i]));
    return f->insts.v[i].node;
}

/* Enumerate the finite extension by unifying ground candidates with
 * inherited patterns. Both the dynamics and the view use this operation. */
static Front *source(void)
{
    Buf buf={0};
    const char *v[]={"false","true"};
    for (unsigned x=0;x<STATES;x++)
        qf_buf_printf(&buf,"x%u: #State & {a:%s,b:%s,c:%s}\n",
                      x,v[x&1],v[x>>1&1],v[x>>2]);
    for (unsigned x=0;x<STATES;x++) for (unsigned u=0;u<2;u++)
        for (unsigned y=0;y<STATES;y++) {
            qf_buf_printf(&buf,"s%u%u%u: #Step & {old:x%u,command:%s,new:x%u}\n",
                          x,u,y,x,v[u],y);
            qf_buf_printf(&buf,"v%u%u%u: #View & {state:x%u,reading:%s,answer:x%u}\n",
                          x,u,y,x,v[u],y);
        }
    Front *f=load_source("proto/observations/history.quad",buf.s);
    qf_buf_free(&buf);
    return f;
}

static Law compile(Front *f,const char *first,const char *second,const char *view)
{
    QfStore *out=qf_store_new();
    Law law={.n=STATES};
    const QfNode *a=instance(f,first), *b=second ? instance(f,second):NULL;
    const QfNode *query=instance(f,view);
    for (unsigned x=0;x<STATES;x++) {
        unsigned matches=0;
        for (unsigned u=0;u<2;u++) for (unsigned y=0;y<STATES;y++) {
            char key[32];
            snprintf(key,sizeof key,"s%u%u%u",x,u,y);
            const QfNode *row=instance(f,key);
            if (qf_unify(f->op,a,row,out,NULL) || (b && qf_unify(f->op,b,row,out,NULL)))
                law.post[x][u]|=bit(y);
            key[0]='v';
            if (qf_unify(f->op,query,instance(f,key),out,NULL)) {
                law.reading[x]=u;
                law.answer[x]=y;
                matches++;
            }
        }
        CHECK(matches==1);
    }
    qf_store_free(out);
    return law;
}

/* Pull disagreements back through a common evidence mask. Unrecorded
 * commands can differ. Branches can diverge even on the same command. */
static bool sufficient(const Law *l,unsigned h,unsigned mask)
{
    unsigned bad[STATES]={0};
    for (unsigned x=0;x<l->n;x++) for (unsigned y=0;y<l->n;y++)
        if (l->answer[x]!=l->answer[y]) bad[x]|=bit(y);
    for (int t=(int)h;t>=0;t--) {
        if (mask&bit(2*t))
            for (unsigned x=0;x<l->n;x++) for (unsigned y=0;y<l->n;y++)
                if (l->reading[x]!=l->reading[y]) bad[x]&=~bit(y);
        if (!t) break;
        unsigned prev[STATES]={0};
        for (unsigned x=0;x<l->n;x++) for (unsigned u=0;u<2;u++) {
            unsigned conflict=0;
            for (unsigned z=0;z<l->n;z++)
                if (l->post[x][u]&bit(z)) conflict|=bad[z];
            for (unsigned y=0;y<l->n;y++) {
                unsigned post=l->post[y][u];
                if (!(mask&bit(2*t-1))) post|=l->post[y][1-u];
                if (post&conflict) prev[x]|=bit(y);
            }
        }
        memcpy(bad,prev,sizeof bad);
    }
    for (unsigned x=0;x<l->n;x++) if (bad[x]) return false;
    return true;
}

/* Independent oracle. Materialize complete trajectories, group them by
 * retained values, and collect the possible answers in each group. */
static void paths(const Law *l,unsigned x,unsigned t,unsigned h,unsigned log,
                  unsigned *groups)
{
    log|=l->reading[x]<<(2*t);
    if (t==h) {
        groups[log]|=bit(l->answer[x]);
        return;
    }
    for (unsigned u=0;u<2;u++) for (unsigned y=0;y<l->n;y++)
        if (l->post[x][u]&bit(y)) paths(l,y,t+1,h,log|(u<<(2*t+1)),groups);
}

static Plans derive(const Law *l,unsigned h)
{
    CHECK(h<=MAX_H);
    Plans p={.h=h};
    unsigned logs[MASKS]={0}, limit=bit(2*h+1);
    for (unsigned x=0;x<l->n;x++) paths(l,x,0,h,0,logs);
    for (unsigned m=0;m<limit;m++) {
        unsigned groups[MASKS]={0};
        bool exact=true;
        for (unsigned k=0;k<limit;k++) {
            unsigned answers=(groups[k&m]|=logs[k]);
            if (answers&(answers-1)) exact=false;
        }
        p.sufficient[m]=sufficient(l,h,m);
        CHECK(p.sufficient[m]==exact);
        for (unsigned b=1;b<limit;b*=2)
            if (m&b) CHECK(!p.sufficient[m^b] || exact);
    }
    return p;
}

static unsigned population(unsigned x)
{
    unsigned n=0;
    for (;x;x&=x-1) n++;
    return n;
}

static unsigned minimum(const Plans *p)
{
    unsigned best=MASKS;
    for (unsigned m=0;m<bit(2*p->h+1);m++)
        if (p->sufficient[m] && population(m)<best) best=population(m);
    return best;
}

/* A partial entry denotes a union of matching ground observations. */
static Catalog catalog(Front *f)
{
    const char *keys[]={"empty","u0","u1","o0","u0o0","u1o0","o1","u0o1","u1o1"};
    Catalog c={0};
    QfStore *out=qf_store_new();
    for (unsigned k=0;k<9;k++) for (unsigned u=0;u<2;u++) for (unsigned o=0;o<2;o++) {
        const QfNode *entry=instance(f,keys[k]);
        const QfNode *ground=instance(f,keys[4+u+3*o]);
        bool ok=qf_unify(f->op,entry,ground,out,NULL)!=NULL;
        CHECK(ok==((!(k%3) || k%3==1+u) && (!(k/3) || k/3==1+o)));
        if (ok) c.allowed[k]|=bit(2*u+o);
    }
    qf_store_free(out);
    return c;
}

static void binary(void)
{
    unsigned checked=0;
    for (unsigned r=0;r<256;r++) for (unsigned visible=0;visible<2;visible++) {
        Law l={.n=2,.answer={0,1},.reading={0,visible}};
        for (unsigned x=0;x<2;x++) for (unsigned u=0;u<2;u++)
            l.post[x][u]=(r>>(4*x+2*u))&3;
        for (unsigned h=0;h<=MAX_H;h++) {
            derive(&l,h);
            checked+=bit(2*h+1);
        }
    }
    printf("History: %u binary relation/view/window/mask checks\n",checked);
}

void history(bool bench)
{
    Front *f=source();
    Law mixed=compile(f,"mixed",NULL,"allBits");
    Law coupled=compile(f,"off","on","allBits");
    Law shift=compile(f,"shift",NULL,"allBits");
    Law delay=compile(f,"delay",NULL,"allBits");
    Law latch=compile(f,"latch",NULL,"allBits");
    Law branch=compile(f,"branch",NULL,"allBits");
    Law part=compile(f,"branch",NULL,"twoBits");
    Law last=compile(f,"off","on","lastBit");
    Law toggle=compile(f,"rise","fall","allBits");
    Law quiet=compile(f,"quiet",NULL,"allBits");
    Catalog entries=catalog(f);
    qf_free(f);
    for (unsigned x=0;x<STATES;x++) for (unsigned u=0;u<2;u++) {
        unsigned swap=((x&1)<<1)|((x&2)>>1);
        toggle.post[x][u]|=quiet.post[x][u];
        CHECK(toggle.post[x][u]==bit((swap^(2*u))+4*u));
        CHECK(mixed.post[x][u]==bit(swap+4*u));
        CHECK(coupled.post[x][u]==bit(swap+4*u*(x&1)));
        CHECK(branch.post[x][u]==(bit(swap)|bit(swap+4)));
        CHECK(shift.post[x][u]==bit((x>>1)+4*u));
        CHECK(delay.post[x][u]==bit((x>>1)+2*(x&2)));
        CHECK(latch.post[x][u]==bit((x&1)+((x&4)>>1)+4*u));
        const Law *full[]={&mixed,&coupled,&shift,&delay,&latch,&branch,&toggle};
        for (unsigned j=0;j<sizeof full/sizeof *full;j++)
            CHECK(full[j]->reading[x]==(x&1) && full[j]->answer[x]==x);
        CHECK(part.reading[x]==(x&1) && last.reading[x]==(x&1));
        CHECK(part.post[x][u]==branch.post[x][u] && last.post[x][u]==coupled.post[x][u]);
        CHECK(part.answer[x]==(x&3) && last.answer[x]==(x&4));
    }
    if (!getenv("QUAD_RESTART_ONLY")) affine(&mixed,&shift,&toggle,&branch);
    if (getenv("QUAD_AFFINE_ONLY")) return;
    restart(&entries,&shift,&toggle,&branch,&part);
    if (getenv("QUAD_RESTART_ONLY")) return;
    binary();
    for (unsigned h=0;h<=MAX_H;h++) {
        Plans m=derive(&mixed,h), c=derive(&coupled,h), s=derive(&shift,h);
        Plans d=derive(&delay,h), b=derive(&branch,h), p=derive(&part,h);
        Plans l=derive(&latch,h), a=derive(&last,h);
        CHECK(minimum(&b)==MASKS && minimum(&p)==(h ? 2:MASKS));
        CHECK(minimum(&d)==(h>=2 ? 2:MASKS));
        CHECK(minimum(&s)==(h>=2 ? 3:MASKS));
        CHECK(minimum(&l)==(h>=2 ? 3:MASKS));
        CHECK(minimum(&a)==(h ? 2:MASKS));
        CHECK(minimum(&m)==(h ? 3:MASKS));
        CHECK(!memcmp(m.sufficient,c.sufficient,sizeof m.sufficient));
        if (!h) continue;
        int pairs=(h+1)/2;
        schedule(&m,"mixed",false,pairs+1,pairs);
        schedule(&c,"coupled",true,pairs+2,pairs>=2 ? pairs:0);
        schedule(&p,"twoBits",false,1,pairs);
        schedule(&b,"branch",false,0,0);
        schedule(&l,"latch",false,h+2,h>=2 ? h+1:0);
        schedule(&l,"latch",true,h+3,h>=2 ? h+1:0);
        schedule(&s,"shift",false,h==2 ? 2:1,h>=2 ? 1:0);
        schedule(&d,"delay",false,1,h/2);
        unsigned commands=0, even=0, odd=0;
        for (unsigned t=0;t<=h;t++) {
            if (t&1) odd|=bit(2*t);
            else even|=bit(2*t);
            if (t) commands|=bit(2*t-1);
        }
        for (unsigned k=0;k<bit(2*h+1);k++) {
            bool enough=(k&even) && (k&odd) && (k&bit(2*h-1));
            CHECK(m.sufficient[k]==enough);
        }
        CHECK(!m.sufficient[commands] && !m.sufficient[even|odd]);
        CHECK(s.sufficient[commands]==(h>=3));
        if (h==2) CHECK(s.sufficient[commands|bit(4)]);
    }
    revisions(&entries,&shift,&toggle,&coupled,&branch,&part,bench);
    puts("History: mixed minimum 3, delayed identification 2, branching permits only the narrower request");
}
