#include "profile.h"
#include "../observations/linear.h"

/* The verifier represents a belief by equations instead of generators.
 * Eliminate the old state, drive and free branch variables together. */
typedef struct { uint64_t old,noise,y; unsigned rhs; } Row;
typedef struct { unsigned n; Row row[WIDTH]; } Dual;

static uint64_t bit(unsigned i) { return UINT64_C(1)<<i; }

static bool test(Row r,unsigned k)
{
    if (k<64) return r.old&bit(k);
    if (k<128) return r.noise&bit(k-64);
    return r.y&bit(k-128);
}

static bool verify(Dual *d,const Affine *a,bool step,unsigned cmd,unsigned reading,const Belief *b)
{
    Row rows[2*WIDTH+2]={0};
    unsigned n=d->n;
    for (unsigned i=0;i<n;i++) {
        rows[i]=d->row[i];
        if (step) { rows[i].old=rows[i].y; rows[i].y=0; }
    }
    if (step) {
        for (unsigned i=0;i<a->n;i++) {
            Row r={.y=bit(i),.rhs=!!(a->column[BIAS]&bit(i))};
            for (unsigned j=0;j<a->n;j++) if (a->column[j]&bit(i)) r.old|=bit(j);
            for (unsigned j=0;j<a->noise.n;j++) if (a->noise.v[j]&bit(i)) r.noise|=bit(j);
            if (a->column[DRIVE]&bit(i)) r.old|=bit(DRIVE);
            rows[n++]=r;
        }
        if (cmd!=OMIT) rows[n++]=(Row){.old=bit(DRIVE),.rhs=cmd};
    }
    if (reading!=OMIT) rows[n++]=(Row){.y=a->reading&(bit(a->n)-1),
                                        .rhs=reading^!!(a->reading&bit(BIAS))};
    unsigned pivots=0;
    for (unsigned k=0;k<128+a->n;k++) {
        unsigned i=pivots;
        while (i<n && !test(rows[i],k)) i++;
        if (i==n) continue;
        Row pivot=rows[i];
        rows[i]=rows[pivots];
        rows[pivots++]=pivot;
        for (i=pivots;i<n;i++) if (test(rows[i],k)) {
            rows[i].old^=pivot.old;
            rows[i].noise^=pivot.noise;
            rows[i].y^=pivot.y;
            rows[i].rhs^=pivot.rhs;
        }
    }
    for (unsigned i=pivots;i<n;i++) if (rows[i].rhs) return b->impossible;
    if (b->impossible) return false;
    d->n=0;
    for (unsigned i=0;i<pivots;i++) {
        Row r=rows[i];
        if (r.old || r.noise) continue;
        if ((unsigned)__builtin_parityll(r.y&b->point)!=r.rhs) return false;
        for (unsigned j=0;j<b->diff.n;j++) if (__builtin_parityll(r.y&b->diff.v[j])) return false;
        d->row[d->n++]=r;
    }
    return d->n+b->diff.n==a->n;
}

static void bound(const char *name,unsigned n)
{
    printf(" %s=",name);
    if (n==NEVER) printf("never");
    else printf("%u",n);
}

static unsigned token(char c) { return c=='?' ? OMIT:c=='0' ? 0:c=='1' ? 1:3; }

bool affine_plan(Profile *p)
{
    if (strcmp(p->policy,"auto") && strcmp(p->policy,"continuous")) return false;
    QIr *ir=qf_elaborate(p->front,NULL);
    if (!ir) { diagnostics(p->front); return false; }
    Affine a;
    bool ok=qa_lower(ir,&a);
    qi_free(ir);
    if (!ok) { fprintf(stderr,"unsupported affine relation or sensor\n"); return false; }
    uint64_t input=0;
    for (unsigned i=0;i<a.n;i++) if (a.column[i]) input|=bit(i);
    if (!p->file) {
        printf("affine bits=%u dependencies=%" PRIx64 " noise_rank=%u",a.n,input,a.noise.n);
        bound("blind",qa_horizon(&a,true,false,true));
        bound("target",qa_horizon(&a,true,true,false));
        bound("full",qa_horizon(&a,true,true,true));
        printf(" state_bytes=%zu\n",sizeof(Belief));
        return true;
    }
    p->peak=sizeof(Belief);
    Belief current=qa_initial(a.n);
    Dual ref={0};
    int n;
    while ((n=request(p))>0) {
        bool advance=!strcmp(p->arg[0],"step");
        if (n!=2 || (!advance && strcmp(p->arg[0],"read"))) return false;
        const char *s=p->arg[1];
        if (advance ? strlen(s)!=3 || s[1]!=':':strlen(s)!=1) return false;
        unsigned cmd=advance ? token(s[0]):OMIT, obs=token(s[advance ? 2:0]);
        if (cmd>OMIT || obs>OMIT) return false;
        Belief next=current;
        if (advance) qa_step(&a,&next,cmd);
        qa_observe(&a,&next,obs);
        if (p->verify) CHECK(verify(&ref,&a,advance,cmd,obs,&next));
        if (next.impossible) { fprintf(stderr,"inconsistent affine evidence\n"); return false; }
        p->work+=current.diff.n+1;
        p->revision++;
        p->tick+=advance;
        bool known=qa_known(&a,&next,false);
        unsigned value=known ? qa_read_bit(a.target,next.point):2;
        unsigned old=qa_known(&a,&current,false) ? qa_read_bit(a.target,current.point):2;
        p->changes+=p->revision==1 || value!=old;
        if (!p->quiet) {
            printf("@%" PRIu64 " tick=%" PRIu64 " free=%u target=%s",p->revision,p->tick,
                   next.diff.n,value==2 ? "unknown":value ? "1":"0");
            if (!next.diff.n) printf(" state=%" PRIu64,next.point);
            putchar('\n');
        }
        current=next;
    }
    return n==0;
}
