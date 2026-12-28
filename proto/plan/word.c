#include "profile.h"
#include "../observations/infer.h"

enum { POINT, TOTAL, ALL, NONE, MAX_DEPTH=64 };
typedef struct {
    Law law;
    unsigned n,h,seed,kind,site;
    uint32_t sum,*x,*y;
    Input *log,prev;
    bool has_prev;
    unsigned active;
    uint8_t *dirty,*fresh;
} Ring;

static uint32_t start(const Ring *r,unsigned i) { return r->seed+i; }

static void remember_peak(Profile *p,const Ring *r,size_t extra)
{
    size_t bytes=r->h*sizeof(Input)+extra;
    if (r->x) bytes+=r->n*(2*sizeof(uint32_t)+2);
    if (p->peak<bytes) p->peak=bytes;
}

static void discard(Ring *r)
{
    free(r->x); free(r->y); free(r->dirty); free(r->fresh);
    r->x=r->y=NULL;
    r->dirty=r->fresh=NULL;
    r->has_prev=false;
}

/* A local replay needs only the shrinking dependency cone. The budget
 * bounds the radius. Coordinates wrap even on very small rings. */
static uint32_t point(Profile *p,const Ring *r)
{
    if (r->x) return r->x[r->site];
    unsigned h=p->tick<r->h ? p->tick:r->h;
    unsigned reach=h*r->law.radius, length=2*reach+1;
    uint32_t rows[2][2*RADIUS*MAX_DEPTH+1];
    remember_peak(p,r,sizeof rows);
    for (unsigned j=0;j<length;j++) {
        unsigned i=(r->site+r->n-reach%r->n+j)%r->n;
        rows[0][j]=p->tick<=r->h ? start(r,i):0;
    }
    for (unsigned t=0;t<h;t++) {
        unsigned edge=(t+1)*r->law.radius;
        Input u=r->log[(p->tick-h+t)%r->h];
        for (unsigned j=edge;j<length-edge;j++) {
            unsigned i=(r->site+r->n-reach%r->n+j)%r->n;
            uint32_t x[TAPS]={0};
            for (unsigned k=0;k<TAPS;k++) if (r->law.deps&(1u<<k))
                x[k]=rows[t%2][j+k-RADIUS];
            rows[1-t%2][j]=law_at(&r->law,x,u.a*(i+1)+u.b);
            p->work++;
        }
    }
    return rows[h%2][reach];
}

static void evolve_ring(Profile *p,Ring *r,Input u,bool incremental)
{
    unsigned n=r->n;
    bool skip=incremental && r->has_prev && u.a==r->prev.a && u.b==r->prev.b;
    memset(r->fresh,0,n);
    r->active=0;
    for (unsigned i=0;i<n;i++) {
        uint32_t y=r->x[i];
        if (!skip || r->dirty[i]) { y=law_eval(&r->law,r->x,n,i,u); p->work++; }
        r->y[i]=y;
        if (y==r->x[i]) continue;
        for (unsigned k=0;k<TAPS;k++) if (r->law.deps&(1u<<k)) {
            unsigned j=(i+n+RADIUS-k)%n;
            if (!r->fresh[j]) { r->fresh[j]=1; r->active++; }
        }
    }
    uint8_t *tmp=r->fresh; r->fresh=r->dirty; r->dirty=tmp;
    uint32_t *row=r->x; r->x=r->y; r->y=row;
    r->prev=u;
    r->has_prev=true;
}

static void restore(Profile *p,Ring *r)
{
    if (r->x) return;
    CHECK(!p->tick || r->h);
    r->x=calloc(r->n,sizeof *r->x);
    r->y=calloc(r->n,sizeof *r->y);
    r->dirty=calloc(r->n,1);
    r->fresh=calloc(r->n,1);
    CHECK(r->x && r->y && r->dirty && r->fresh);
    remember_peak(p,r,0);
    if (p->tick<=r->h)
        for (unsigned i=0;i<r->n;i++) r->x[i]=start(r,i);
    unsigned h=p->tick<r->h ? p->tick:r->h;
    for (unsigned j=0;j<h;j++) evolve_ring(p,r,r->log[(p->tick-h+j)%r->h],false);
}

/* Only the actual command sequence can authorize a detail recovery.
 * The sum recurrence never supplies a missing spatial fact. */
static bool execute_word(Profile *p,Ring *r)
{
    bool auto_mode=!strcmp(p->policy,"auto"), delay=!strcmp(p->policy,"deferred");
    bool sparse=!strcmp(p->policy,"incremental");
    if (!auto_mode && !delay && !sparse && strcmp(p->policy,"continuous")) return false;
    if (delay && !r->h) { fprintf(stderr,"no replay proof within history budget\n"); return false; }
    if (!auto_mode && !delay) r->h=0;
    p->snapshots=true;
    if (r->h) { r->log=calloc(r->h,sizeof *r->log); CHECK(r->log); }
    const bool verify=p->verify;
    Oracle o={0};
    if (verify) {
        o.x=calloc(r->n,sizeof *o.x); o.y=calloc(r->n,sizeof *o.y);
        CHECK(o.x && o.y);
        for (unsigned i=0;i<r->n;i++) o.x[i]=start(r,i);
    }
    uint64_t tri=(uint64_t)r->n*(r->n+1)/2;
    r->sum=(uint32_t)(r->n*r->seed+tri-r->n);
    r->kind=NONE;
    remember_peak(p,r,0);
    if (!r->h || (!auto_mode && !delay)) restore(p,r);
    bool ok=true;
    int n;
    while ((n=request(p))>0) {
        Input u={0};
        bool step=!strcmp(p->arg[0],"step");
        if (step) {
            if (n!=3 || !natural(p->arg[1],UINT32_MAX,&u.a) ||
                !natural(p->arg[2],UINT32_MAX,&u.b)) { ok=false; break; }
        } else if (!strcmp(p->arg[0],"watch") && n==2) {
            if (!strcmp(p->arg[1],"total")) r->kind=TOTAL;
            else if (!strcmp(p->arg[1],"all")) r->kind=ALL;
            else if (!strcmp(p->arg[1],"none")) r->kind=NONE;
            else if (natural(p->arg[1],r->n-1,&r->site)) r->kind=POINT;
            else { ok=false; break; }
        } else { ok=false; break; }
        uint64_t cone=r->h+r->law.radius*r->h*(r->h-1);
        bool wide=r->kind==ALL || (r->kind==TOTAL && !r->law.closed);
        bool same=r->has_prev && r->prev.a==u.a && r->prev.b==u.b;
        bool incremental=sparse || (auto_mode && same && 2*r->active<r->n);
        bool defer=delay || (auto_mode && r->h && !wide &&
            (r->kind!=POINT || cone<(incremental ? r->active:r->n)));
        if (defer) discard(r);
        else restore(p,r);
        if (step) {
            if (verify) law_reference(p->front,&r->law,&o,r->n,u);
            if (r->h) r->log[p->tick%r->h]=u;
            if (r->x) evolve_ring(p,r,u,incremental);
            if (r->law.closed)
                r->sum=r->law.sum_scale*r->sum+r->law.sum_drive*(uint32_t)(u.a*tri+u.b*r->n)
                    +r->law.sum_bias*r->n;
            p->tick++;
        }
        if (wide) restore(p,r);
        if (verify) {
            CHECK(o.x && o.y);
            if (r->x) CHECK(!memcmp(r->x,o.x,r->n*sizeof *o.x));
        }
        p->revision++;
        if (!p->quiet) printf("@%" PRIu64 " tick=%" PRIu64 " policy=%s",p->revision,p->tick,
                              defer ? "deferred":incremental ? "incremental":"continuous");
        p->changes+=r->kind!=NONE;
        if (r->kind==POINT) {
            uint32_t v=point(p,r);
            if (verify) CHECK(v==o.x[r->site]);
            if (!p->quiet) printf(" site=%u value=%u",r->site,v);
        } else if (r->kind==TOTAL) {
            uint32_t sum=r->law.closed ? r->sum:0,ref=0;
            if (!r->law.closed) {
                CHECK(r->x);
                for (unsigned i=0;i<r->n;i++) sum+=r->x[i];
            }
            if (verify) {
                for (unsigned i=0;i<r->n;i++) ref+=o.x[i];
                CHECK(sum==ref);
            }
            if (!p->quiet) printf(" total=%u",sum);
        } else if (r->kind==ALL && !p->quiet) {
            CHECK(r->x);
            for (unsigned i=0;i<r->n;i++) printf(" %u",r->x[i]);
        }
        if (!p->quiet) putchar('\n');
        if (delay && r->x) discard(r);
    }
    discard(r);
    free(r->log);
    free(o.x); free(o.y);
    return ok && n==0;
}

bool word_plan(Profile *p)
{
    Ring r={0};
    unsigned budget=0;
    if (!scalar(p,"sites",1048576,&r.n) || r.n<3 ||
        !scalar(p,"history",MAX_DEPTH,&budget) || !scalar(p,"seed",UINT32_MAX,&r.seed)) return false;
    r.law=infer(p->front,param(p,"law"));
    if (r.law.error) { fprintf(stderr,"law: %s\n",r.law.error); return false; }
    unsigned bound=r.law.bound ? r.law.bound:r.law.horizon;
    r.h=bound<=budget ? bound:0;
    if (!p->file) {
        printf("word32 sites=%u offsets=",r.n);
        for (int i=0;i<TAPS;i++) if (r.law.deps&(1u<<i)) printf("%+d ",i-RADIUS);
        printf("sum=%s proof=%s bound=%u budget=%u replay=%s\n",r.law.closed ? "closed":"scan",
               bound ? "sufficient":r.law.scalar ? "persistent":"unknown",bound,budget,r.h ? "eligible":"refused");
        return true;
    }
    return execute_word(p,&r);
}
