#include "timeplan.h"

/* Time within a segment is measured in movement units. A crossing at
 * either boundary counts. No interpolation convention is assumed. */
Window event_window(int l,int h,int c,int lo,int hi,int t)
{
    int left=max(l,lo-c), right=min(h,hi+c);
    if (left>right || lo>hi || l>h || c<0) return (Window){INCONSISTENT,0,0};
    if (left>=t) return (Window){FORCED,0,0};
    int first=max(0,t-right), last=c-max(0,max(lo-t,t-hi));
    if (first>last) return (Window){EXCLUDED,0,0};
    return (Window){lo>=t ? FORCED:POSSIBLE,first,last};
}

static void invalidate(Timeline *s)
{
    s->certificate=0;
    s->safe=s->now;
    s->revision++;
}

static void activate(Timeline *s,int at)
{
    s->now=at;
    if (s->pending && s->change[0].at==at) {
        s->rate=s->change[0].rate;
        s->pending--;
        memmove(s->change,s->change+1,s->pending*sizeof *s->change);
    }
    invalidate(s);
}

bool announce(Timeline *s,int at,int rate)
{
    if (at<s->now || at>MAX_TIME || rate<0 || rate>MAX_RATE) return false;
    if (at==s->now) s->rate=rate;
    else {
        unsigned j=0;
        while (j<s->pending && s->change[j].at<at) j++;
        if (j==s->pending || s->change[j].at!=at) {
            if (s->pending==INPUT_LIMIT) return false;
            memmove(s->change+j+1,s->change+j,(s->pending-j)*sizeof *s->change);
            s->pending++;
        }
        s->change[j]=(Interrupt){at,rate};
    }
    invalidate(s);
    return true;
}

/* A conditional endpoint can narrow a forecast. Never borrow that
 * future information for an irrevocable advance. */
bool issue(Timeline *s,int end,const int *bounds,Forecast *f)
{
    if (end<s->now || end>MAX_TIME) return false;
    if (s->pending && end>s->change[0].at) {
        if (bounds) return false;
        end=s->change[0].at;
    }
    int c=(end-s->now)*s->rate;
    int lo=bounds ? bounds[0]:s->past[0].lo-c;
    int hi=bounds ? bounds[1]:s->past[0].hi+c;
    *f=(Forecast){.end=end,.safe=end};
    bool valid=true;
    for (unsigned i=0;i<s->count;i++) {
        Summary b=s->past[i];
        int level=s->level[i];
        f->event[i]=event_window(b.lo,b.hi,c,lo,hi,level);
        if (f->event[i].verdict==INCONSISTENT) valid=false;
        if (b.hi>=level || (!b.forced && b.cut<=b.hi)) f->safe=s->now;
        else if (s->rate) f->safe=min(f->safe,s->now+(level-b.hi-1)/s->rate);
    }
    invalidate(s);
    if (valid) {
        s->certificate=s->revision;
        s->safe=f->safe;
    } else f->safe=s->now;
    return true;
}

/* A sample is evidence about a trajectory. Unlike a skip it may leave
 * an event uncertain. It cannot silently span a scheduled interaction. */
bool sample_time(Timeline *s,int at,int lo,int hi)
{
    if (at<s->now || at>MAX_TIME || lo>hi || (s->pending && at>s->change[0].at)) return false;
    int c=(at-s->now)*s->rate;
    Summary next[EVENTS];
    for (unsigned i=0;i<s->count;i++) {
        next[i]=extend(s->past[i],lo,hi,c,s->level[i]);
        if (next[i].lo>next[i].hi) return false;
    }
    memcpy(s->past,next,s->count*sizeof *next);
    activate(s,at);
    return true;
}

bool skip(Timeline *s,uint64_t token,int at)
{
    if (!token || s->certificate!=token || at>s->safe || at<=s->now) return false;
    int c=(at-s->now)*s->rate;
    return sample_time(s,at,s->past[0].lo-c,s->past[0].hi+c);
}

static const char *const label[]={"inconsistent","excluded","possible","forced"};
static Verdict history(Summary s)
{
    return s.forced ? FORCED:s.cut<=s.hi ? POSSIBLE:EXCLUDED;
}

static bool signed_value(const char *s,int *out)
{
    bool neg=*s=='-';
    unsigned value;
    if (!natural(s+neg,MAX_TIME,&value)) return false;
    *out=neg ? -(int)value:(int)value;
    return true;
}

static bool revision_number(const char *s,uint64_t *out)
{
    uint64_t n=0;
    if (!*s) return false;
    for (;*s;s++) {
        if (*s<'0' || *s>'9') return false;
        unsigned d=*s-'0';
        if (n>(UINT64_MAX-d)/10) return false;
        n=n*10+d;
    }
    *out=n;
    return true;
}

static bool field(Profile *p,const InstInfo *item,const char *name,int *out)
{
    unsigned id=feat_lookup(p->front,qf_sym(p->front,name));
    const QfNode *v=node_arc(item->node,id);
    if (!v || !(v->flags&NF_VALUE) || v->lo!=v->hi || v->lo< -MAX_TIME || v->lo>MAX_TIME) return false;
    *out=(int)v->lo;
    return true;
}

/* Forward interval walk for a second check. Keep the possible endpoints
 * of paths that have never hit. Try crossing from that set at each unit. */
static Window check_window(int l,int h,int c,int lo,int hi,int t)
{
    if (l>hi+c || h<lo-c || lo>hi) return (Window){0};
    int first=-1,last=-1;
    if (max(max(l,t),lo-c)<=min(h,hi+c)) first=last=0;
    h=min(h,t-1);
    for (int i=1;i<=c && l<=h;i++) {
        if (h==t-1 && lo-(c-i)<=t && t<=hi+(c-i)) {
            if (first<0) first=i;
            last=i;
        }
        l--;
        h=min(t-1,h+1);
    }
    if (first<0) return (Window){EXCLUDED,0,0};
    return (Window){max(l,lo)<=min(h,hi) ? POSSIBLE:FORCED,first,last};
}

bool time_plan(Profile *p)
{
    if (strcmp(p->policy,"auto") && strcmp(p->policy,"continuous")) return false;
    Timeline s={0};
    int low,high;
    if (!field(p,p->plan,"low",&low) || !field(p,p->plan,"high",&high) || high<low ||
        !field(p,p->plan,"rate",&s.rate) || s.rate<0 || s.rate>MAX_RATE) return false;
    for (unsigned i=0;i<p->front->insts.n;i++) {
        const InstInfo *inst=&p->front->insts.v[i];
        if (inst==p->plan) continue;
        if (s.count==EVENTS || !field(p,inst,"level",&s.level[s.count])) return false;
        s.name[s.count]=inst->name;
        s.past[s.count]=initial(low,high,s.level[s.count]);
        s.count++;
    }
    if (!s.count) return false;
    if (!p->file) {
        printf("timeline rate=%d initial=[%d,%d] bytes=%zu\n",s.rate,low,high,sizeof s);
        for (unsigned i=0;i<s.count;i++)
            printf("event %s threshold=%d evidence=continuous-rate-bound\n",s.name[i],s.level[i]);
        return true;
    }
    p->peak=sizeof s;
    int n;
    while ((n=request(p))>0) {
        uint64_t old=s.certificate;
        char **args=p->arg;
        unsigned t=0,r;
        uint64_t token=0;
        int bounds[2];
        if (n<2 || s.revision==UINT64_MAX) return false;
        if (!strcmp(args[0],"advance")) {
            if (!revision_number(args[1],&token)) return false;
        } else if (!natural(args[1],MAX_TIME,&t)) return false;
        if (!strcmp(args[0],"predict") && (n==2 || n==4)) {
            if (n==4 && (!signed_value(args[2],&bounds[0]) || !signed_value(args[3],&bounds[1]))) return false;
            Forecast f;
            if (!issue(&s,t,n==4 ? bounds:NULL,&f)) return false;
            int budget=(f.end-s.now)*s.rate;
            if (old && !p->quiet) printf("retract prediction=%" PRIu64 "\n",old);
            if (!p->quiet) printf("@%" PRIu64 " valid=%d end=%d safe=%d token=%" PRIu64 "\n",
                                 s.revision,s.now,f.end,f.safe,s.certificate);
            for (unsigned i=0;i<s.count;i++) {
                Window w=f.event[i];
                if (p->verify) {
                    int l=s.past[i].lo,h=s.past[i].hi;
                    Window x=check_window(l,h,budget,n==4 ? bounds[0]:l-budget,n==4 ? bounds[1]:h+budget,s.level[i]);
                    CHECK(x.verdict==w.verdict && x.earliest==w.earliest && x.latest==w.latest);
                }
                if (!p->quiet) {
                    printf("  %s %s",s.name[i],label[w.verdict]);
                    if (w.verdict>=POSSIBLE) {
                        int d=max(1,s.rate);
                        printf(" first=[%d/%d,%d/%d]",s.now*d+w.earliest,d,s.now*d+w.latest,d);
                    }
                    putchar('\n');
                }
            }
        } else {
            if (!strcmp(args[0],"input") && n==3 && natural(args[2],MAX_RATE,&r)) {
                if (!announce(&s,t,r)) return false;
            } else if (!strcmp(args[0],"sample") && n==4 && signed_value(args[2],&bounds[0]) && signed_value(args[3],&bounds[1])) {
                if (!sample_time(&s,t,bounds[0],bounds[1])) return false;
            } else if (!strcmp(args[0],"advance") && n==3 && natural(args[2],MAX_TIME,&r)) {
                if (!skip(&s,token,r)) { fprintf(stderr,"stale or unsafe advance\n"); return false; }
            } else return false;
            if (old && !p->quiet) printf("retract prediction=%" PRIu64 "\n",old);
            if (!p->quiet) {
                printf("@%" PRIu64 " valid=%d rate=%d range=[%d,%d]",s.revision,s.now,s.rate,s.past[0].lo,s.past[0].hi);
                for (unsigned i=0;i<s.count;i++) printf(" %s=%s",s.name[i],label[history(s.past[i])]);
                putchar('\n');
            }
        }
        p->changes+=!!old+!!s.certificate;
        p->work+=s.count;
        p->revision=s.revision;
        p->tick=s.now;
    }
    return n==0;
}
