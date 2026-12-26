#include "history.h"

/* Each vertex retains the previous window's overlap, oldest field first.
 * The two new bits name the command and reading bought at the next tick. */
enum { VERTICES=MASKS/4 };
typedef struct {
    int cost, period;
    unsigned edge[VERTICES];
} Cycle;

static int price(unsigned edge,unsigned vertices)
{
    unsigned append=edge/vertices;
    return (int)((append&1)+(append>>1));
}

static bool legal(const Plans *p,unsigned m,bool loss)
{
    if (!p->sufficient[m]) return false;
    if (loss) for (unsigned i=0;i<=p->h;i++)
        if (!p->sufficient[m&~(1u<<(2*i))]) return false;
    return true;
}

/* Improve a feasible cycle until integer vertex potentials prove that
 * no walk can beat its average in the limit. */
static Cycle cheapest(const Plans *p,bool loss)
{
    CHECK(p->h && p->h<=MAX_H);
    unsigned n=1u<<(2*p->h-1);
    bool allowed[MASKS];
    for (unsigned i=0;i<4*n;i++) allowed[i]=legal(p,i,loss);
    if (!allowed[4*n-1]) return (Cycle){0};
    Cycle best={2,1,{4*n-1}};
    for (;;) {
        int d[VERTICES]={0};
        unsigned pred[VERTICES], changed=n;
        for (unsigned v=0;v<n;v++) pred[v]=4*n;
        for (unsigned round=0;round<n;round++) {
            changed=n;
            for (unsigned m=0;m<4*n;m++) if (allowed[m]) {
                unsigned from=m%n, to=m>>2;
                int bound=d[from]+best.period*price(m,n)-best.cost;
                if (d[to]>bound) {
                    d[to]=bound;
                    pred[to]=m;
                    changed=to;
                }
            }
            if (changed==n) break;
        }
        if (changed==n) {
            /* Verify the lower bound and a legal periodic witness. */
            for (unsigned m=0;m<4*n;m++) if (allowed[m])
                CHECK(d[m>>2]-d[m%n]<=best.period*price(m,n)-best.cost);
            int sum=0;
            for (int j=0;j<best.period;j++) {
                unsigned m=best.edge[j], next=best.edge[(j+1)%best.period];
                CHECK(allowed[m] && m>>2==next%n);
                sum+=price(m,n);
            }
            CHECK(sum==best.cost);
            return best;
        }
        /* A relaxation in round n reaches a negative cycle backwards. */
        for (unsigned j=0;j<n;j++) {
            CHECK(pred[changed]<4*n);
            changed=pred[changed]%n;
        }
        Cycle better={0};
        unsigned v=changed;
        do {
            unsigned m=pred[v];
            CHECK(m<4*n && (unsigned)better.period<n);
            better.edge[better.period++]=m;
            better.cost+=price(m,n);
            v=m%n;
        } while (v!=changed);
        for (int i=0;i<better.period/2;i++) {
            int j=better.period-1-i;
            unsigned tmp=better.edge[i];
            better.edge[i]=better.edge[j];
            better.edge[j]=tmp;
        }
        CHECK(better.cost*best.period<best.cost*better.period);
        best=better;
    }
}

void schedule(const Plans *p,const char *name,bool loss,int cost,int period)
{
    Cycle c=cheapest(p,loss);
    CHECK(!!period==!!c.period && c.cost*period==cost*c.period);
    if (!c.period) return;
    printf("Schedule: %s depth=%u losses=%d fields/tick=%d/%d cycle=",
           name,p->h,loss,c.cost,c.period);
    for (int i=0;i<c.period;i++)
        putchar(".UOB"[c.edge[i]>>(2*p->h-1)]);
    putchar('\n');
}
