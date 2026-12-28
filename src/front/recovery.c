#include "front/queries.h"
#include "observe/recovery.h"

/* Start with every pair of possible physical states. A common command
 * moves both. When readings are available only equal reports survive.
 * The first depth without a disagreement is exact for an arbitrary prior. */
static void physical(const QiRelation *r, bool sensed, uint32_t *state, uint32_t *answer)
{
    uint64_t pairs[QP_STATES]={0}, same[QP_STATES]={0};
    unsigned n=1u<<r->registers;
    uint64_t domain=r->legal;
    for (unsigned i=0; i<n; i++)
        for (unsigned u=0; u<(1u<<r->commands); u++) domain|=r->next[i][u];
    for (unsigned x=0; x<n; x++) {
        if (domain & qp_bit(x)) pairs[x]=domain;
        for (unsigned y=0; y<n; y++)
            if (!sensed || r->sensor[x]==r->sensor[y]) same[x]|=qp_bit(y);
    }
    *state=*answer=QP_PERSISTENT;
    for (unsigned h=0;;h++) {
        bool distinct=false, conflict=false;
        uint64_t next[QP_STATES]={0};
        for (unsigned x=0; x<n; x++) {
            uint64_t ys=pairs[x];
            distinct|=(ys & ~qp_bit(x))!=0;
            if (!ys) continue;
            if (!conflict) conflict=qp_answers(r,ys,qp_fields(r))!=qp_bit(r->value[x]);
            for (unsigned u=0; u<(1u<<r->commands); u++) {
                uint64_t left=r->next[x][u], right=0, work=ys;
                while (work) right|=r->next[qp_first_bit(&work)][u];
                while (left) {
                    unsigned i=qp_first_bit(&left);
                    next[i]|=right & same[i];
                }
            }
        }
        if (!conflict && *answer==QP_PERSISTENT) *answer=h;
        if (!distinct) { *state=h; return; }
        if (!memcmp(next,pairs,sizeof pairs)) return;
        memcpy(pairs,next,sizeof pairs);
    }
}

static unsigned alphabet(const QiRelation *r, QpEvidence *symbols)
{
    unsigned count=0, width=r->commands+r->readings, size=1u<<width, mask=(1u<<r->commands)-1;
    /* Known first, then partial, finally the completely omitted packet. */
    for (unsigned known=size; known--;) for (unsigned i=0; i<size; i++) {
        if (i&~known) continue;
        symbols[count++]=(QpEvidence){{i&mask,known&mask},{i>>r->commands,known>>r->commands}};
    }
    return count;
}

static bool enumerate(const QiRelation *r, QpAutomaton *a)
{
    a->sets[a->n=1]=r->prior & r->legal;
    if (!a->sets[1]) return false;
    for (unsigned i=1; i<=a->n; i++) {
        a->answers[i]=qp_answers(r,a->sets[i],qp_fields(r));
        for (unsigned l=0; l<a->letters; l++) {
            uint64_t after=qp_image(r,a->sets[i],a->symbols[l],NULL);
            if (!after) continue;
            unsigned j=1;
            while (j<=a->n && a->sets[j]!=after) j++;
            if (j>a->n) {
                if (a->n==r->proof_budget) return false;
                a->n++;
                a->sets[j]=after;
                a->parent[j]=i;
                a->via[j]=l;
            }
            a->next[i*a->letters+l]=(uint16_t)j;
        }
    }
    return true;
}

/* Refusals count as observations. Repeatedly refine the answer
 * partition by the class reached after each possible future packet. */
static bool partition(QpAutomaton *a, QpRecovery *p)
{
    uint16_t *tmp=qf_xcalloc(a->n+1,sizeof *tmp);
    uint64_t budget=UINT64_C(50000000);
    for (unsigned i=1; i<=a->n; i++) {
        a->equiv[i]=1;
        for (unsigned j=0; j<a->letters; j++)
            if (!!qp_transition(a,i,j)!=!!qp_transition(a,1,j)) p->conditional=true;
    }
    for (;;) {
        unsigned count=0;
        for (unsigned j=1; j<=a->n; j++) {
            unsigned i=1;
            for (; i<j; i++) {
                if (a->equiv[i]!=a->equiv[j] || a->answers[i]!=a->answers[j] || tmp[i]!=i) continue;
                unsigned l=0;
                for (; l<a->letters; l++) {
                    if (!budget--) { free(tmp); return false; }
                    if (a->equiv[qp_transition(a,i,l)]!=a->equiv[qp_transition(a,j,l)]) break;
                }
                if (l==a->letters) break;
            }
            tmp[j]=i;
            count+=i==j;
        }
        if (!memcmp(tmp,a->equiv,(a->n+1)*sizeof *tmp)) {
            p->classes=count;
            break;
        }
        memcpy(a->equiv,tmp,(a->n+1)*sizeof *tmp);
    }
    free(tmp);
    return true;
}

static unsigned endpoint(const QpAutomaton *a, unsigned key, unsigned l)
{
    unsigned n=a->n+1;
    unsigned x=qp_transition(a,key/n,l), y=qp_transition(a,key%n,l);
    if (!x || !y || x==y) return 0;
    return x<y ? n*x+y : n*y+x;
}

static void measure_pair(const QiRelation *r, QpRecovery *p, const QpAutomaton *a, unsigned key, unsigned rank)
{
    unsigned x=key/(a->n+1), y=key%(a->n+1);
    if (p->exact_set<rank) p->exact_set=rank;
    if (a->equiv[x]==a->equiv[y]) return;
    if (p->predictive<rank) p->predictive=rank;
    if (a->answers[x]==a->answers[y]) return;
    for (unsigned mask=1; mask<=qp_fields(r); mask++)
        if (p->fields[mask]<rank && qp_answers(r,a->sets[x],mask)!=qp_answers(r,a->sets[y],mask))
            p->fields[mask]=rank;
}

typedef struct { unsigned parent, letter; } Parent;

static QpWord prefix(const QpAutomaton *a, QfArena *mem, unsigned node)
{
    unsigned size=0;
    for (unsigned i=node; i>1; i=a->parent[i]) size++;
    QpEvidence *v=size ? qf_alloc(mem,size*sizeof *v) : NULL;
    QpWord word={size,v};
    for (; node>1; node=a->parent[node]) v[--size]=a->symbols[a->via[node]];
    return word;
}

/* Find a future observation or rejected packet distinguishing two
 * observer states. Traversing unordered pairs preserves the witness. */
static void probe(const QpAutomaton *a, QfArena *mem, unsigned key, Parent *path,
                  uint32_t *queue, QpWitness *w)
{
    unsigned n=a->n+1;
    if (a->answers[key/n]!=a->answers[key%n]) return;
    memset(path,0,n*n*sizeof *path);
    queue[0]=key;
    path[key].parent=key;
    unsigned stop=0, head=0, tail=1;
    while (head<tail && !stop) {
        unsigned k=queue[head++];
        for (unsigned l=0; l<a->letters; l++) {
            unsigned x=qp_transition(a,k/n,l), y=qp_transition(a,k%n,l);
            if (x==y) continue;
            unsigned next=x<y ? x*n+y : y*n+x;
            if (path[next].parent) continue;
            path[next]=(Parent){k,l};
            if (!x || !y || a->answers[x]!=a->answers[y]) { stop=next; break; }
            queue[tail++]=next;
        }
    }
    if (!stop) return;
    unsigned size=0;
    for (unsigned k=stop; k!=key; k=path[k].parent) size++;
    QpEvidence *v=qf_alloc(mem,size*sizeof *v);
    w->probe=(QpWord){size,v};
    for (unsigned k=stop; k!=key; k=path[k].parent) v[--size]=a->symbols[path[k].letter];
}

static void witness(const QpAutomaton *a, QfArena *mem, QpRecovery *p, unsigned end,
                    Parent *path, uint32_t *queue)
{
    if (!end) return;
    unsigned n=a->n+1;
    QpWitness *w=qf_alloc(mem,sizeof *w);
    w->repeat=p->predictive==QP_PERSISTENT;
    unsigned size=0, root=end;
    if (w->repeat) {
        for (unsigned j=0; j<n*n; j++) end=path[end].parent;
        root=end;
        do { size++; root=path[root].parent; } while (root!=end);
    } else {
        while (path[root].parent) { root=path[root].parent; size++; }
    }
    w->left=prefix(a,mem,root/n);
    w->right=prefix(a,mem,root%n);
    QpEvidence *v=size ? qf_alloc(mem,size*sizeof *v) : NULL;
    w->common=(QpWord){size,v};
    for (unsigned k=end; size; k=path[k].parent) v[--size]=a->symbols[path[k].letter];
    probe(a,mem,end,path,queue,w);
    p->witness=w;
}

/* Peeling pairs with no predecessors computes one plus the longest
 * incoming disagreement. A remaining pair has an arbitrarily long
 * legal prefix. Use complete packets in the suffix only. */
static bool suffixes(QfArena *mem, const QiRelation *r, QpRecovery *p, const QpAutomaton *a)
{
    unsigned n=a->n+1;
    if ((uint64_t)n*n*a->full>UINT64_C(32000000)) return false;
    uint32_t *indegree=calloc(n*n,sizeof *indegree), *queue=malloc(n*n*sizeof *queue);
    Parent *path=calloc(n*n,sizeof *path);
    if (!queue || !indegree || !path) { free(path); free(queue); free(indegree); return false; }
    unsigned end=0;
    p->predictive=p->exact_set=0;
    memset(p->fields,0,sizeof p->fields);
    for (unsigned x=1; x<n; x++) for (unsigned y=x+1; y<n; y++)
        for (unsigned l=0; l<a->full; l++) {
            unsigned k=endpoint(a,x*n+y,l);
            if (k) indegree[k]++;
        }
    unsigned head=0, tail=0;
    for (unsigned x=1; x<n; x++) for (unsigned y=x+1; y<n; y++)
        if (!indegree[x*n+y]) queue[tail++]=x*n+y;
    for (unsigned h=1; head<tail; h++) {
        unsigned stop=tail;
        while (head<stop) {
            unsigned pair=queue[head++];
            measure_pair(r,p,a,pair,h);
            if (a->equiv[pair/n]!=a->equiv[pair%n]) end=pair;
            for (unsigned l=0; l<a->full; l++) {
                unsigned k=endpoint(a,pair,l);
                if (k && !--indegree[k]) {
                    path[k]=(Parent){pair,l};
                    queue[tail++]=k;
                }
            }
        }
    }
    for (unsigned k=0; k<n*n; k++) if (indegree[k]) {
        measure_pair(r,p,a,k,QP_PERSISTENT);
        if (a->equiv[k/n]==a->equiv[k%n]) continue;
        end=k;
        for (unsigned l=0; l<a->full; l++) {
            unsigned next=endpoint(a,k,l);
            if (next && indegree[next]) path[next]=(Parent){k,l};
        }
    }
    witness(a,mem,p,end,path,queue);
    free(path);
    free(indegree);
    free(queue);
    return true;
}

void qi_recovery(QIr *ir)
{
    QiRelation *r=ir->relation;
    QpRecovery *p=&r->recovery;
    p->command_state=p->command_answer=p->evidence_state=p->evidence_answer=QP_UNKNOWN;
    p->predictive=p->exact_set=QP_UNKNOWN;
    for (unsigned i=0; i<=qp_fields(r); i++) p->fields[i]=QP_UNKNOWN;
    if (!r->proof_budget || !r->legal) return;
    physical(r,false,&p->command_state,&p->command_answer);
    physical(r,true,&p->evidence_state,&p->evidence_answer);
    QfMark mark=qf_arena_mark(ir->mem);
    QpAutomaton *a=qf_alloc(ir->mem,sizeof *a);
    unsigned n=r->proof_budget+1, letters=1;
    for (unsigned i=0; i<r->commands+r->readings; i++) letters*=3;
    a->symbols=qf_alloc(ir->mem,letters*sizeof *a->symbols);
    a->full=1u<<(r->commands+r->readings);
    a->letters=alphabet(r,a->symbols);
    a->sets=qf_alloc(ir->mem,n*sizeof *a->sets);
    a->answers=qf_alloc(ir->mem,n*sizeof *a->answers);
    a->parent=qf_alloc(ir->mem,n*sizeof *a->parent);
    a->via=qf_alloc(ir->mem,n*sizeof *a->via);
    a->next=qf_alloc(ir->mem,n*letters*sizeof *a->next);
    a->equiv=qf_alloc(ir->mem,n*sizeof *a->equiv);
    if (!enumerate(r,a) || !partition(a,p) || !suffixes(ir->mem,r,p,a)) {
        qf_arena_release(ir->mem,mark);
        return;
    }
    p->beliefs=a->n;
    p->observer=a;
}

static void bound(Buf *out, const char *label, uint32_t v)
{
    qf_buf_printf(out," %s=",label);
    if (v==QP_UNKNOWN) qf_buf_puts(out,"unknown");
    else if (v==QP_PERSISTENT) qf_buf_puts(out,"persistent");
    else qf_buf_printf(out,"%u",v);
}

void qi_recovery_text(Buf *out, const QIr *ir)
{
    const QiRelation *r=ir->relation;
    const QpRecovery *p=&r->recovery;
    qf_buf_puts(out,"identification");
    bound(out,"commands.state",p->command_state);
    bound(out,"commands.answer",p->command_answer);
    bound(out,"evidence.state",p->evidence_state);
    bound(out,"evidence.answer",p->evidence_answer);
    qf_buf_printf(out,"\nreplay beliefs=%u classes=%u",p->beliefs,p->classes);
    bound(out,"states",p->exact_set);
    bound(out,"predictive",p->predictive);
    bound(out,"joint",p->fields[qp_fields(r)]);
    if (p->observer) qf_buf_printf(out," validation=%s",p->conditional ? "prefix" : "packet");
    qf_buf_putc(out,'\n');
    for (unsigned i=0; i<r->outputs; i++) {
        qf_buf_puts(out,"replay");
        bound(out,ir->observations[r->field[i]].name,p->fields[1u<<i]);
        qf_buf_putc(out,'\n');
    }
}
