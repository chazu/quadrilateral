#include "relate.h"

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
        if (a==b) {
            p->encode[a]=p->codes;
            p->decode[p->codes++]=a;
        } else p->encode[a]=p->encode[b];
        for (unsigned i=2;i<=p->count;i++)
            if (!!p->next[i][a]!=!!p->next[1][a]) p->conditional=true;
    }
    p->code_bits=p->codes<=2 ? 1:p->codes<=4 ? 2:4;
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

typedef struct { unsigned parent, letter; } Edge;

static unsigned depth(Proof *p,Edge *path,unsigned *last)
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
                if (y && !--degree[y]) {
                    if (path) path[y]=(Edge){pair,a};
                    queue[tail++]=y;
                }
            }
        }
        h++;
    }
    bool infinite=tail!=p->classes*(p->classes-1)/2;
    if (infinite) for (unsigned i=1;i<size;i++)
        if (degree[i]) distinguish(p,i,UNBOUNDED);
    if (path && !infinite) {
        CHECK(tail && last);
        *last=queue[tail-1];
    }
    if (path && infinite) {
        /* Follow only residual predecessors. After size steps the
         * cursor must lie on a cycle. */
        for (unsigned i=1;i<size;i++) if (degree[i]) {
            *last=i;
            for (unsigned a=0;a<p->letters;a++) {
                unsigned y=successor(p,i,a);
                if (y && degree[y]) path[y]=(Edge){i,a};
            }
        }
        for (unsigned i=0;i<size;i++) *last=path[*last].parent;
        CHECK(*last);
    }
    free(queue);
    free(degree);
    return infinite ? UNBOUNDED:h;
}

bool analyze(const Model *m,Proof *p)
{
    if (m->subject) return false;
    *p=(Proof){.fields=(1u<<m->outputs)-1};
    if (!reachable(m,p) || !admit_rules(m,p)) return false;
    minimize(p);
    p->recovery=depth(p,NULL,NULL);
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
    fprintf(out,"effective_inputs=%u packed_bits=%u\n",p->codes,p->code_bits);
    explain_rules(m,out);
    fprintf(out,"validation=%s\n",p->conditional ? "check before eviction":"independent of prefix");
}

/* Reconstruct one path in chronological order from predecessor edges.
 * A cycle returns to its starting unordered pair, possibly swapped. */
static unsigned unwind(const Edge *path,unsigned last,uint8_t *word,unsigned *start)
{
    unsigned node=last,n=0;
    while (path[node].parent) {
        word[n++]=path[node].letter;
        node=path[node].parent;
        if (node==last) break;
    }
    for (unsigned i=0;i<n/2;i++) {
        uint8_t x=word[i];
        word[i]=word[n-i-1];
        word[n-i-1]=x;
    }
    *start=node;
    return n;
}

/* A target requests a prefix from the seed. Without a target, search
 * ordered class pairs for a continuation that separates the answers. */
static unsigned find_word(const Proof *p,unsigned start,unsigned target,uint8_t *word)
{
    unsigned size=target ? BELIEFS:(p->count+1)*BELIEFS;
    Edge *path=calloc(size,sizeof *path);
    unsigned *queue=malloc(size*sizeof *queue);
    CHECK(path && queue && start);
    queue[0]=start;
    unsigned head=0,tail=1,last=0;
    while (head<tail) {
        unsigned x=queue[head++];
        if (target ? x==target:p->result[x/BELIEFS]!=p->result[x%BELIEFS]) {
            last=x;
            break;
        }
        for (unsigned a=0;a<p->letters;a++) {
            unsigned y=p->next[x%BELIEFS][a];
            if (!target) y+=BELIEFS*p->next[x/BELIEFS][a];
            if (!y || y==start || path[y].parent) continue;
            path[y]=(Edge){x,a};
            queue[tail++]=y;
        }
    }
    unsigned first;
    CHECK(last);
    unsigned length=unwind(path,last,word,&first);
    CHECK(first==start);
    free(path);
    free(queue);
    return length;
}

/* Check the witness against the original relation. Neither the class
 * numbers nor the selected representative enter this evaluation. */
static uint64_t follow(const Model *m,uint64_t states,const uint8_t *word,unsigned n)
{
    for (unsigned i=0;i<n;i++) {
        unsigned u=word[i]%(1u<<m->controls);
        uint64_t next=0;
        while (states) next|=m->post[take_bit(&states)][u];
        states=next&m->filter[word[i]>>m->controls];
    }
    return states;
}

static void show_word(const Model *m,FILE *out,const char *label,const uint8_t *word,unsigned n)
{
    fprintf(out,"%s (%u)",label,n);
    for (unsigned i=0;i<n;i++) {
        fprintf(out," %u",word[i]%(1u<<m->controls));
        if (m->readings) fprintf(out,":%u",word[i]>>m->controls);
    }
    fputc('\n',out);
}

static uint64_t show_answer(const Model *m,FILE *out,unsigned branch,uint64_t states)
{
    uint64_t tuples=0;
    while (states) tuples|=bit(m->value[take_bit(&states)]);
    fprintf(out,"answer %c",'A'+branch);
    if (!tuples) fputs(" refused",out);
    uint64_t remaining=tuples;
    while (remaining) {
        unsigned v=take_bit(&remaining);
        for (unsigned i=0;i<m->outputs;i++)
            fprintf(out,"%s%s=%u",i ? ",":" ",m->observe[i].name,(v>>i)&1);
    }
    fputc('\n',out);
    return tuples;
}

void witness(const Model *m,Proof *p,FILE *out)
{
    if (!p->recovery) { fputs("One predictive class. No history required.\n",out); return; }
    unsigned size=(p->count+1)*BELIEFS, last=0, first;
    Edge *path=calloc(size,sizeof *path);
    uint8_t *word=malloc(size), *common=malloc(size);
    CHECK(path && word && common);
    unsigned h=depth(p,path,&last);
    CHECK(h==p->recovery);
    unsigned n=unwind(path,last,common,&first);
    bool cycle=h==UNBOUNDED;
    CHECK(cycle ? first==last && n:n+1==h);
    fprintf(out,"%s\n",cycle ? "No finite replay suffix. Repeat the cycle arbitrarily.":
            "One fewer frame cannot preserve every future answer and refusal.");
    uint64_t states[2],answers[2];
    for (unsigned i=0;i<2;i++) {
        unsigned target=i ? first%BELIEFS:first/BELIEFS;
        unsigned count=find_word(p,1,target,word);
        show_word(m,out,i ? "prefix B":"prefix A",word,count);
        states[i]=follow(m,m->initial,word,count);
        CHECK(states[i]);
    }
    show_word(m,out,cycle ? "cycle":"common suffix",common,n);
    unsigned probe=find_word(p,last,0,word);
    show_word(m,out,"probe",word,probe);
    for (unsigned i=0;i<2;i++) {
        states[i]=follow(m,states[i],common,n);
        CHECK(states[i]);
        answers[i]=show_answer(m,out,i,follow(m,states[i],word,probe));
    }
    CHECK(answers[0]!=answers[1]);
    free(path);
    free(word);
    free(common);
}
