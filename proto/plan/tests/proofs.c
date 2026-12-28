#include "engine.h"

/* This oracle uses concrete subsets, including empty, rather than the
 * compiler's reachable numbering or its minimized transition graph. */
enum { MAX_SET=16 };
typedef struct {
    unsigned size, letters, answer[MAX_SET], step[MAX_SET][4];
} Observer;

static Observer observer(const Model *m,bool seen)
{
    unsigned n=1u<<m->bits;
    Observer o={.size=1u<<n,.letters=seen ? 4:2};
    for (unsigned s=1;s<o.size;s++) for (unsigned x=0;x<n;x++) if (s&(1u<<x)) {
        o.answer[s]|=1u<<m->value[x];
        for (unsigned u=0;u<2;u++) for (unsigned y=0;y<n;y++) if (m->post[x][u]&bit(y)) {
            unsigned a=seen ? u+2*m->reading[y]:u;
            o.step[s][a]|=1u<<y;
        }
    }
    return o;
}

/* Follow possible logs forward. Keeping subsets of every posterior
 * preserves existence of ambiguity and makes the sequence descend. */
static void unique(const Observer *o,unsigned state,unsigned query)
{
    unsigned sets=(1u<<o->size)-2;
    unsigned h=0, first=UNBOUNDED, joint=UNBOUNDED;
    for (;;) {
        unsigned next=0;
        bool many=false, disagree=false;
        for (unsigned s=1;s<o->size;s++) if (sets&(1u<<s)) {
            many|=!!(s&(s-1));
            disagree|=!!(o->answer[s]&(o->answer[s]-1));
            for (unsigned a=0;a<o->letters;a++)
                for (unsigned t=o->step[s][a];t;t=(t-1)&o->step[s][a]) next|=1u<<t;
        }
        if (!many && first==UNBOUNDED) first=h;
        if (!disagree && joint==UNBOUNDED) joint=h;
        if (!many || next==sets) break;
        CHECK(!(next&~sets));
        sets=next;
        h++;
    }
    CHECK(first==state && joint==query);
}

static unsigned reachable(const Observer *o,unsigned seed)
{
    unsigned seen=1u<<seed;
    for (;;) {
        unsigned old=seen;
        for (unsigned s=1;s<o->size;s++) if (old&(1u<<s))
            for (unsigned a=0;a<o->letters;a++) seen|=1u<<o->step[s][a];
        if (old==seen) return seen&~1u;
    }
}

/* Mark two prefixes distinguishable if some continuation, including
 * the empty one, changes the answer or the validity of an input. */
static void check(const Model *m,const Proof *p)
{
    Observer basic=observer(m,false), o=observer(m,true);
    unique(&basic,p->blind,p->blind_requested);
    unique(&o,p->full,p->requested);
    unsigned possible=reachable(&o,m->initial), keys[MAX_SET]={0}, found=0;
    for (unsigned i=1;i<=p->count;i++) {
        unsigned s=p->belief[i];
        CHECK(s && s<o.size && !keys[s] && p->result[i]==o.answer[s]);
        keys[s]=i;
        found|=1u<<s;
    }
    CHECK(found==possible);

    bool different[MAX_SET][MAX_SET]={0};
    for (unsigned a=0;a<o.size;a++) for (unsigned b=0;b<o.size;b++)
        different[a][b]=o.answer[a]!=o.answer[b];
    bool changed;
    do {
        changed=false;
        for (unsigned a=1;a<o.size;a++) for (unsigned b=1;b<o.size;b++) {
            if (different[a][b]) continue;
            for (unsigned u=0;u<o.letters;u++) if (different[o.step[a][u]][o.step[b][u]]) {
                different[a][b]=changed=true;
                break;
            }
        }
    } while (changed);
    bool conditional=false;
    for (unsigned a=1;a<o.size;a++) if (keys[a]) {
        for (unsigned b=1;b<o.size;b++) if (keys[b])
            CHECK(different[a][b]==(p->rep[keys[a]]!=p->rep[keys[b]]));
        for (unsigned u=0;u<o.letters;u++) {
            conditional|=!!o.step[a][u]!=!!o.step[m->initial][u];
            unsigned next=p->next[keys[a]][p->symbol[u]];
            CHECK(!different[o.step[a][u]][p->belief[next]]);
        }
    }
    CHECK(conditional==p->conditional);

    /* Pull distinguishable pairs back one common legal input at a
     * time. This checks both infinite and minimum finite delays. */
    unsigned expected=UNBOUNDED;
    for (unsigned h=0;;h++) {
        bool before[MAX_SET][MAX_SET];
        memcpy(before,different,sizeof before);
        bool any=false, progress=false;
        for (unsigned a=1;a<o.size;a++) if (keys[a])
            for (unsigned b=1;b<o.size;b++) if (keys[b] && before[a][b]) {
                any=true;
                bool survives=false;
                for (unsigned u=0;u<o.letters;u++) {
                    unsigned x=o.step[a][u],y=o.step[b][u];
                    if (x && y && before[x][y]) survives=true;
                }
                if (!survives) { different[a][b]=false; progress=true; }
            }
        if (!any) { expected=h; break; }
        if (!progress) break;
    }
    CHECK(expected==p->recovery);
}

/* In each finite case drive a fresh deferred reader past wraparound.
 * Try a conflicting reading first whenever one exists. */
static unsigned exercise(const Model *m,const Proof *p,unsigned seed)
{
    Observer o=observer(m,true);
    Engine *e=start_engine(m,p,DEFERRED);
    CHECK(e);
    unsigned now=m->initial,refused=0;
    Frame frame;
    char why[128];
    CHECK(execute(e,&(Request){.all=true},&frame,why,sizeof why));
    for (unsigned t=0;t<2*p->recovery+4;t++) {
        seed=seed*1664525u+1013904223u;
        unsigned a=seed>>30;
        for (unsigned j=0;j<o.letters;j++) if (!o.step[now][j]) {
            CHECK(!execute(e,&(Request){.step=true,.base=j},&frame,why,sizeof why));
            refused++;
            break;
        }
        while (!o.step[now][a]) a=(a+1)%o.letters;
        unsigned next=o.step[now][a];
        CHECK(execute(e,&(Request){.step=true,.base=a},&frame,why,sizeof why));
        CHECK(frame.revision==t+2 && frame.tick==t+1);
        unsigned n;
        const Row *rows=current_view(e,&n);
        CHECK(n==m->lanes && frame.count==(o.answer[now]==o.answer[next] ? 0:n));
        for (unsigned i=0;i<n;i++) CHECK(rows[i].tuples==o.answer[next]);
        now=next;
    }
    stop_engine(e);
    return refused;
}

/* Recompute every query window by advancing pairs of concrete beliefs.
 * This avoids the quotient and the elimination order in analyze.c. */
void field_checks(const Model *m,const Proof *p)
{
    unsigned n=p->count;
    CHECK(n<=64);
    unsigned next[64][LETTERS]={0};
    uint64_t answers[64][1<<OUTPUTS]={0};
    for (unsigned i=0;i<n;i++) {
        for (unsigned a=0;a<p->letters;a++) {
            uint64_t dest=0;
            for (unsigned x=0;x<(1u<<m->bits);x++) if (p->belief[i+1]&bit(x)) {
                unsigned u=a%(1u<<m->controls);
                dest|=m->post[x][u]&m->filter[a>>m->controls];
            }
            unsigned k=0;
            while (k<=n && p->belief[k]!=dest) k++;
            CHECK(k<=n);
            next[i][a]=k;
        }
        for (unsigned mask=1;mask<=p->fields;mask++)
            for (unsigned x=0;x<(1u<<m->bits);x++) if (p->belief[i+1]&bit(x))
                answers[i][mask]|=bit(m->value[x]&mask);
    }
    uint64_t partners[64]={0};
    for (unsigned i=0;i<n;i++) partners[i]=n==64 ? UINT64_MAX:bit(n)-1;
    unsigned expected[1<<OUTPUTS];
    for (unsigned i=1;i<=p->fields;i++) expected[i]=UNBOUNDED;
    for (unsigned h=0;;h++) {
        uint64_t after[64]={0};
        bool bad[1<<OUTPUTS]={0};
        for (unsigned i=0;i<n;i++) for (unsigned j=0;j<n;j++) if (partners[i]&bit(j)) {
            for (unsigned f=1;f<=p->fields;f++) bad[f]|=answers[i][f]!=answers[j][f];
            for (unsigned a=0;a<p->letters;a++) {
                unsigned x=next[i][a], y=next[j][a];
                if (x && y) after[x-1]|=bit(y-1);
            }
        }
        for (unsigned f=1;f<=p->fields;f++) if (!bad[f] && expected[f]==UNBOUNDED) expected[f]=h;
        if (!memcmp(after,partners,sizeof after)) break;
        memcpy(partners,after,sizeof after);
    }
    for (unsigned f=1;f<=p->fields;f++) CHECK(p->window[f]==expected[f]);
}

void proof_checks(void)
{
    unsigned tested=0,sync=0,guarded=0,refused=0;
    for (unsigned bits=1;bits<=2;bits++) {
        unsigned limit=bits==1 ? 81:65536;
        for (unsigned code=0;code<limit;code++) {
            Model m={.lanes=5,.bits=bits,.controls=1,.outputs=1,.readings=1,.capacity=MAX_HISTORY};
            unsigned n=1u<<bits, v=code;
            m.initial=(code&1) ? 1:bit(n)-1;
            for (unsigned x=0;x<n;x++) {
                m.reading[x]=x>>(bits-1);
                m.filter[m.reading[x]]|=bit(x);
                m.value[x]=x&1;
                for (unsigned u=0;u<2;u++) {
                    m.post[x][u]=bits==1 ? (v%3)+1:bit(v%4);
                    v/=bits==1 ? 3:4;
                }
            }
            Proof p;
            CHECK(analyze(&m,&p));
            check(&m,&p);
            field_checks(&m,&p);
            if (!p.blocked) refused+=exercise(&m,&p,code);
            tested++;
            sync+=p.recovery!=UNBOUNDED;
            guarded+=p.recovery!=UNBOUNDED && p.conditional;
        }
    }
    CHECK(tested==65617 && guarded && guarded<sync && refused);
    printf("Planner evidence: %u invalid packets refused before a valid retry\n",refused);
    printf("Planner proofs: %u relations, %u finite observer bounds, %u require prefix validation\n",
           tested,sync,guarded);
}
