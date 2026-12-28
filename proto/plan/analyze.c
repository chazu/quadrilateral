#include "plan.h"

/* Each row is a bit set of possible partners after two runs received
 * the same evidence. Keep diagonal pairs since branching can split them. */
static void unique(const Model *m,bool sensor,unsigned *full,unsigned *requested)
{
    unsigned n=1u<<m->bits;
    uint64_t pairs[STATES]={0}, all=m->filter[0]|m->filter[1];
    for (unsigned i=0;i<n;i++) pairs[i]=all;
    *full=*requested=UNBOUNDED;
    for (unsigned h=0;;h++) {
        bool different=false, conflict=false;
        uint64_t next[STATES]={0};
        for (unsigned i=0;i<n;i++) {
            uint64_t rest=pairs[i]&~bit(i);
            different|=rest!=0;
            while (rest) conflict|=m->value[i]!=m->value[take_bit(&rest)];
            for (unsigned u=0;u<(1u<<m->controls);u++) {
                uint64_t partners=pairs[i], targets=0;
                while (partners) targets|=m->post[take_bit(&partners)][u];
                uint64_t own=m->post[i][u];
                while (own) {
                    unsigned y=take_bit(&own);
                    next[y]|=targets & (sensor ? m->filter[m->reading[y]]:all);
                }
            }
        }
        if (!conflict && *requested==UNBOUNDED) *requested=h;
        if (!different) { *full=h; return; }
        if (!memcmp(next,pairs,sizeof pairs)) return;
        for (unsigned i=0;i<n;i++) CHECK(!(next[i]&~pairs[i]));
        memcpy(pairs,next,sizeof pairs);
    }
}

/* A belief is the set of feasible current states after the whole log.
 * Every nonempty set we retain has a realizing input prefix. */
static bool reachable(const Model *m,Proof *p)
{
    p->letters=1u<<(m->controls+m->readings);
    p->belief[++p->count]=m->initial;
    for (unsigned i=1;i<=p->count;i++) {
        uint64_t states=p->belief[i];
        while (states) p->result[i]|=bit(m->value[take_bit(&states)]);
        for (unsigned a=0;a<p->letters;a++) {
            unsigned u=a%(1u<<m->controls);
            uint64_t post=0;
            states=p->belief[i];
            while (states) post|=m->post[take_bit(&states)][u];
            post&=m->filter[a>>m->controls];
            if (!post) continue;
            unsigned j=1;
            while (j<=p->count && p->belief[j]!=post) j++;
            if (j>p->count) {
                if (j==BELIEFS) {
                    fprintf(stderr,"plan: more than %u reachable sets, cannot certify this profile\n",BELIEFS-1);
                    return false;
                }
                p->belief[++p->count]=post;
            }
            p->next[i][a]=j;
        }
    }
    return true;
}

/* Two prefixes may merge exactly when they give the same joint answer
 * now and every continuation gives the same answers and refusals. */
static bool same(const Proof *p,unsigned i,unsigned j)
{
    if (p->result[i]!=p->result[j]) return false;
    for (unsigned a=0;a<p->letters;a++)
        if (p->rep[p->next[i][a]]!=p->rep[p->next[j][a]]) return false;
    return true;
}

static void minimize(Proof *p)
{
    /* The empty set is a separate rejection, including at depth zero. */
    for (unsigned i=1;i<=p->count;i++) p->rep[i]=1;
    for (;;) {
        uint8_t rep[BELIEFS]={0};
        unsigned classes=0;
        for (unsigned i=1;i<=p->count;i++) {
            unsigned j=1;
            while (j<i && !same(p,i,j)) j++;
            rep[i]=j;
            classes+=i==j;
        }
        if (!memcmp(rep,p->rep,sizeof rep)) { p->classes=classes; break; }
        memcpy(p->rep,rep,sizeof rep);
    }
    for (unsigned i=1;i<=p->count;i++) for (unsigned a=0;a<p->letters;a++)
        p->next[i][a]=p->rep[p->next[i][a]];
    /* A bit that never affects the next class cannot dirty a replica. */
    for (unsigned a=0;a<p->letters;a++) {
        unsigned b=0;
        for (;b<a;b++) {
            unsigned i=1;
            while (i<=p->count && p->next[i][a]==p->next[i][b]) i++;
            if (i>p->count) break;
        }
        p->symbol[a]=b;
        for (unsigned i=2;i<=p->count;i++)
            if (!!p->next[i][a]!=!!p->next[1][a]) p->conditional=true;
    }
}

/* Unequal pairs of deterministic observer states form a graph. A path
 * of length h witnesses two legal starts that need more than h letters.
 * Repeatedly strip sources. A residual cycle defeats any finite suffix. */
static unsigned successor(const Proof *p,unsigned pair,unsigned a)
{
    unsigned x=p->next[pair/BELIEFS][a], y=p->next[pair%BELIEFS][a];
    if (!x || !y || x==y) return 0;
    return x<y ? x*BELIEFS+y:y*BELIEFS+x;
}

/* At removal round h this pair survives some h-1 input suffix and
 * none of length h. A query needs to distinguish it only when the
 * two projected answers differ. Unremoved pairs survive forever. */
static void distinguish(Proof *p,unsigned pair,unsigned h)
{
    uint64_t a=p->result[pair/BELIEFS], b=p->result[pair%BELIEFS];
    if (a==b) return;
    for (unsigned f=1;f<=p->fields;f++) if (p->window[f]<h)
        if (project_tuples(a,f)!=project_tuples(b,f)) p->window[f]=h;
}

static unsigned depth(Proof *p)
{
    if (p->classes==1) return 0;
    unsigned size=(p->count+1)*BELIEFS;
    unsigned *degree=calloc(size,sizeof *degree), *queue=malloc(size*sizeof *queue);
    CHECK(degree && queue);
    for (unsigned i=1;i<=p->count;i++) if (p->rep[i]==i)
        for (unsigned j=i+1;j<=p->count;j++) if (p->rep[j]==j)
            for (unsigned a=0;a<p->letters;a++) degree[successor(p,i*BELIEFS+j,a)]++;
    unsigned head=0,tail=0,h=0;
    for (unsigned i=1;i<=p->count;i++) if (p->rep[i]==i)
        for (unsigned j=i+1;j<=p->count;j++) if (p->rep[j]==j && !degree[i*BELIEFS+j])
            queue[tail++]=i*BELIEFS+j;
    while (head<tail) {
        unsigned stop=tail;
        while (head<stop) {
            unsigned pair=queue[head++];
            distinguish(p,pair,h+1);
            for (unsigned a=0;a<p->letters;a++) {
                unsigned y=successor(p,pair,a);
                if (y && !--degree[y]) queue[tail++]=y;
            }
        }
        h++;
    }
    bool infinite=tail!=p->classes*(p->classes-1)/2;
    if (infinite) for (unsigned i=1;i<size;i++)
        if (degree[i]) distinguish(p,i,UNBOUNDED);
    free(queue);
    free(degree);
    return infinite ? UNBOUNDED:h;
}

bool analyze(const Model *m,Proof *p)
{
    *p=(Proof){.fields=(1u<<m->outputs)-1};
    if (!reachable(m,p)) return false;
    minimize(p);
    p->recovery=depth(p);
    unique(m,false,&p->blind,&p->blind_requested);
    unique(m,m->readings!=0,&p->full,&p->requested);
    for (unsigned x=0;x<(1u<<m->bits);x++) for (unsigned u=0;u<(1u<<m->controls);u++) {
        uint64_t s=m->post[x][u];
        p->branching|=(s&(s-1))!=0;
    }
    if (p->recovery==UNBOUNDED) p->blocked="persistent observer differences";
    else if (p->recovery>m->capacity) p->blocked="insufficient history capacity";
    return true;
}

static void bound(FILE *out,const char *name,unsigned h)
{
    fprintf(out," %s=",name);
    if (h==UNBOUNDED) fputs("never",out);
    else fprintf(out,"%u",h);
}

static void names(FILE *out,const Model *m,unsigned deps)
{
    if (!deps) fputs(" constant",out);
    for (unsigned j=0;j<m->bits;j++) if (deps&(1u<<j)) fprintf(out," %s",m->before[j].name);
    for (unsigned j=0;j<m->controls;j++) if (deps&(1u<<(j+m->bits))) fprintf(out," %s",m->command[j].name);
    fputc('\n',out);
}

/* Test influence on the complete successor relation. Individual
 * marginals can miss an input that only changes a correlation. */
static unsigned depends(const Model *m,const unsigned *values)
{
    unsigned deps=0, n=1u<<m->bits, commands=values ? 1:1u<<m->controls;
    for (unsigned j=0;j<m->bits+(values ? 0:m->controls);j++) {
        for (unsigned x=0;x<n;x++) for (unsigned u=0;u<commands;u++) {
            unsigned flipped=(u*n+x)^(1u<<j);
            bool differs=values ? values[x]!=values[flipped]:
                m->post[x][u]!=m->post[flipped%n][flipped/n];
            if (differs) deps|=1u<<j;
        }
    }
    return deps;
}

void explain(const Model *m,const Proof *p,FILE *out)
{
    fprintf(out,"population=%u history=%u states=%u relation=%s width=%u gates=%u\n",
            m->lanes,m->capacity,1u<<m->bits,p->branching ? "branching":"deterministic",m->width,m->work);
    for (unsigned i=0;i<m->bits;i++)
        fprintf(out,"register[%u] %s %s -> %s\n",i,m->before[i].name,
                m->ir->cells[m->before[i].cell].path,m->ir->cells[m->after[i].cell].path);
    for (unsigned i=0;i<m->controls;i++)
        fprintf(out,"command[%u] %s %s\n",i,m->command[i].name,m->ir->cells[m->command[i].cell].path);
    fputs("successor depends on",out);
    names(out,m,depends(m,NULL));
    for (unsigned i=0;i<m->outputs;i++) {
        unsigned v[STATES];
        for (unsigned x=0;x<(1u<<m->bits);x++) v[x]=(m->value[x]>>i)&1;
        fprintf(out,"answer[%u] %s depends on",i,m->observe[i].name);
        names(out,m,depends(m,v));
    }
    if (m->readings) {
        fprintf(out,"reading %s depends on",m->sensor.name);
        names(out,m,depends(m,m->reading));
    }
    unsigned effective=0;
    for (unsigned j=0;j<m->controls;j++) for (unsigned a=0;a<p->letters;a++)
        if (p->symbol[a]!=p->symbol[a^(1u<<j)]) effective|=1u<<(m->bits+j);
    fputs("predictive commands",out);
    names(out,m,effective);
    fprintf(out,"unique from any start:");
    bound(out,"state_commands",p->blind);
    bound(out,"answer_commands",p->blind_requested);
    bound(out,"state_evidence",p->full);
    bound(out,"answer_evidence",p->requested);
    fprintf(out,"\nreachable_sets=%u predictive_classes=%u",p->count,p->classes);
    bound(out,"replay",p->recovery);
    fprintf(out," deferred=%s\n",p->blocked ? p->blocked:"eligible");
    for (unsigned i=0;i<m->outputs;i++) {
        fprintf(out,"field %s",m->observe[i].name);
        bound(out,"replay",p->window[1u<<i]);
        fputc('\n',out);
    }
    fputs("joint",out);
    bound(out,"replay",p->window[p->fields]);
    fputc('\n',out);
    fprintf(out,"validation=%s\n",p->conditional ? "check before eviction":"independent of prefix");
}
