#include "authority.h"
#include "reference.h"
#include "profile.h"

/* A journal entry records the accepted choice at a single boundary.
 * A start carries a new identity. A replay reuses its recorded identity. */
typedef enum { START, STEP, END } Op;
typedef struct { Op op; unsigned input, expected; } Command;
typedef struct {
    Command cmd;
    uint64_t life;
    unsigned tick, state, answer;
} Event;
typedef struct { unsigned length; Event row[MAX_HISTORY]; } Journal;
typedef struct { void *data; size_t bytes; Journal log; } Snapshot;
typedef struct {
    QWorld *w;
    QwPhen id;
    QnCell bound[BOOL_CELLS];
    Journal log;
} Branch;
typedef struct {
    const Model *m;
    const Strategy *s;
    char actual[300], assertion[300];
    uint64_t universe;
} Program;

typedef enum { APPEND, CORRECT, MARK, RESTORE } Operation;
typedef struct {
    Operation op;
    bool attempt;
    Command cmd[MAX_HISTORY];
    unsigned length,index;
} Transaction;

typedef enum { OK, CAPACITY, LIFETIME, EXPECTATION, POSITION, NO_SNAPSHOT, ERROR } Status;
static const char *const error_name[]={"ok","capacity","lifetime","contradiction","position","no-snapshot","world-error"};
static const char *const op_name[]={"start","step","end"};

static const Event *last(const Journal *j)
{
    return j->length ? &j->row[j->length-1]:NULL;
}

static const Event *live(const Journal *j)
{
    const Event *e=last(j);
    return e && e->cmd.op!=END ? e:NULL;
}

static bool build(const Program *p,Branch *b)
{
    const QIr *ir=p->m->ir;
    if (qi_instantiate(ir,1,NULL,&b->w,NULL)!=QW_OK) return false;
    QWorld *w=b->w;
    for (unsigned i=0;i<ir->ncells;i++)
        if (qw_find(w,ir->cells[i].path,&b->bound[i])!=QW_OK) return false;
    char names[STATES][8];
    const char *atoms[STATES];
    unsigned n=1u<<p->m->bits;
    for (unsigned i=0;i<n;i++) {
        snprintf(names[i],sizeof names[i],"s%u",i);
        atoms[i]=names[i];
    }
    QwKind kind;
    QnCell a,bound;
    if (qw_instance(w,p->m->subject,&b->id)!=QW_OK ||
        qw_enum_kind(w,"successors",atoms,n,&kind)!=QW_OK ||
        qw_set_cell(w,p->actual,kind,p->universe,&a)!=QW_OK ||
        qw_set_cell(w,p->assertion,kind,p->universe,&bound)!=QW_OK ||
        qw_build_begin(w,b->id)!=QW_OK) return false;
    QnStatus status=qn_set_equal(qw_net(w),a,bound);
    qw_build_end(w);
    if (status!=QN_OK || qw_run(w,0)!=QW_OK) return false;
    qw_log_changes(w,true);
    return true;
}

static bool save(const Branch *b,Snapshot *snap)
{
    void *bytes=NULL;
    size_t n;
    if (qw_snapshot(b->w,&bytes,&n)!=QW_OK) return false;
    free(snap->data);
    *snap=(Snapshot){bytes,n,b->log};
    return true;
}

static bool load(Branch *b,const Snapshot *snap)
{
    if (qw_restore(b->w,snap->data,snap->bytes)!=QW_OK) return false;
    b->log=snap->log;
    return true;
}

static void pin(uint8_t *d,const Field *f,unsigned n,unsigned x)
{
    for (unsigned i=0;i<n;i++) d[f[i].cell]&=1u<<(x>>i&1);
}

/* Install the entire witness at one boundary. Setting one cell at a
 * time would test intermediate mixtures of old and new assignments. */
static bool witness_row(const Program *p,Branch *b,unsigned x,unsigned u,unsigned y)
{
    const Model *m=p->m;
    uint8_t d[BOOL_CELLS];
    memset(d,3,sizeof d);
    pin(d,m->before,m->bits,x);
    pin(d,m->command,m->controls,u);
    pin(d,m->after,m->bits,y);
    pin(d,m->observe,m->outputs,m->value[x]);
    QNet *net=qw_net(b->w);
    for (unsigned i=0;i<m->ir->ncells;i++) if (d[i]!=3) {
        if (!(m->ir->cells[i].mask&d[i]) || qn_stage_set(net,b->bound[i],d[i])!=QN_OK) return false;
    }
    return qn_begin_epoch(net)==QN_OK && qn_propagate(net)==QN_OK;
}

static Status apply(const Program *p,Branch *b,Command c,uint64_t life)
{
    Journal *j=&b->log;
    QWorld *w=b->w;
    if (j->length>=p->m->capacity) return CAPACITY;
    bool active=qw_alive(w,b->id);
    if (active!=(live(j)!=NULL)) return ERROR;
    if (active==(c.op==START)) return LIFETIME;
    Event e={.cmd=c,.life=life};
    if (c.op==START) {
        e.state=__builtin_ctzll(p->m->initial);
        if (qw_start(w,b->id)!=QW_OK || qw_input_set(w,p->actual,bit(e.state))!=QW_OK) return ERROR;
    } else {
        e.life=last(j)->life;
        unsigned x=last(j)->state;
        if (qw_get_set(w,p->actual)!=bit(x)) return ERROR;
        if (c.op==END) {
            e.state=x;
            if (qw_end(w,b->id)!=QW_OK) return ERROR;
        } else {
            unsigned y=p->s->decision[x][c.input];
            if (!(bit(y)&p->s->winning&p->m->post[x][c.input]) ||
                !witness_row(p,b,x,c.input,y) || qw_input_set(w,p->actual,bit(y))!=QW_OK ||
                qw_run(w,qw_now(w)+1)!=QW_OK) return ERROR;
            e.state=y;
            if (c.expected!=STATES) {
                /* This input commits its base before checking equality.
                 * A contradiction must discard the entire private branch. */
                size_t before,after;
                qw_changes(w,&before);
                QwStatus status=qw_input_set(w,p->assertion,bit(c.expected));
                qw_changes(w,&after);
                if (status==QW_ECONTRADICTION && c.expected!=y && after>before) return EXPECTATION;
                if (status!=QW_OK || c.expected!=y || qw_input_set(w,p->assertion,p->universe)!=QW_OK)
                    return ERROR;
            }
        }
    }
    if (qw_alive(w,b->id)!=(c.op!=END) ||
        (c.op!=END && qw_get_set(w,p->actual)!=bit(e.state))) return ERROR;
    e.tick=qw_now(w);
    e.answer=p->m->value[e.state];
    j->row[j->length++]=e;
    return OK;
}

static Status replay(const Program *p,Branch *b,const Journal *j)
{
    for (unsigned i=0;i<j->length;i++) {
        const Event *e=&j->row[i];
        Status status=apply(p,b,e->cmd,e->life);
        if (status!=OK) return status;
    }
    return OK;
}

static Status stage(const Program *p,const Branch *old,const Snapshot *saved,Branch *b,
                    const Transaction *tx,uint64_t *next)
{
    if (!build(p,b)) return ERROR;
    if (tx->op==RESTORE) {
        if (!saved->data) return NO_SNAPSHOT;
        return load(b,saved) ? OK:ERROR;
    }
    if (tx->op==CORRECT) {
        Journal changes=old->log;
        if (tx->index>=changes.length || changes.row[tx->index].cmd.op!=STEP) return POSITION;
        changes.row[tx->index].cmd=tx->cmd[0];
        return replay(p,b,&changes);
    }
    Snapshot temp={0};
    bool ok=save(old,&temp) && load(b,&temp);
    free(temp.data);
    if (!ok || qw_hash(b->w)!=qw_hash(old->w)) return ERROR;
    for (unsigned i=0;i<tx->length;i++) {
        if (tx->cmd[i].op==START) {
            if (*next==UINT64_MAX) return ERROR;
            (*next)++;
        }
        Status status=apply(p,b,tx->cmd[i],*next);
        if (status!=OK) return status;
    }
    return OK;
}

static bool equal(const Event *a,const Event *b)
{
    if (!a || !b) return a==b;
    return a->cmd.op==b->cmd.op && a->cmd.input==b->cmd.input && a->cmd.expected==b->cmd.expected &&
           a->tick==b->tick && a->life==b->life && a->state==b->state && a->answer==b->answer;
}

static bool same_view(const Event *a,const Event *b)
{
    if (!a || !b) return a==b;
    return a->life==b->life && a->answer==b->answer;
}

/* A consumer applies signed replacements by position. A removed
 * lifetime may leave the same answer under a different identity. */
typedef struct { uint64_t revision; Journal log; Event view; } Replica;

static void print_row(char sign,unsigned pos,const Event *e)
{
    printf("%c row=%u op=%s tick=%u life=%" PRIu64 " state=%u answer=%u",sign,pos+1,
           op_name[e->cmd.op],e->tick,e->life,e->state,e->answer);
    if (e->cmd.op==STEP) printf(" input=%u",e->cmd.input);
    if (e->cmd.expected!=STATES) printf(" expected=%u",e->cmd.expected);
    putchar('\n');
}

static void publish(Replica *r,const Journal *old,const Journal *j,uint64_t parent,bool quiet)
{
    CHECK(r->revision==parent && r->log.length==old->length);
    if (!quiet) printf("@%" PRIu64 " parent=%" PRIu64 " tick=%u rows=%u\n",
                       parent+1,parent,last(j) ? last(j)->tick:0,j->length);
    unsigned n=j->length>old->length ? j->length:old->length;
    for (unsigned i=0;i<n;i++) {
        const Event *a=i<old->length ? &old->row[i]:NULL;
        const Event *b=i<j->length ? &j->row[i]:NULL;
        if (equal(a,b)) continue;
        if (a) {
            CHECK(equal(&r->log.row[i],a));
            r->log.row[i]=(Event){0};
            if (!quiet) print_row('-',i,a);
        }
        if (b) {
            CHECK(!r->log.row[i].life);
            r->log.row[i]=*b;
            if (!quiet) print_row('+',i,b);
        }
    }
    r->log.length=j->length;
    const Event *a=live(old),*b=live(j);
    if (!same_view(a,b)) {
        if (a) {
            CHECK(same_view(&r->view,a));
            if (!quiet) printf("- live=%" PRIu64 " answer=%u\n",a->life,a->answer);
            r->view=(Event){0};
        }
        if (b) {
            CHECK(!r->view.life);
            if (!quiet) printf("+ live=%" PRIu64 " answer=%u\n",b->life,b->answer);
            r->view=*b;
        }
    }
    r->revision++;
}

static void verify_branch(const Program *p,const Branch *a,const Replica *r)
{
    Branch b={0};
    CHECK(build(p,&b) && replay(p,&b,&a->log)==OK);
    CHECK(qw_hash(a->w)==qw_hash(b.w) && qw_now(a->w)==qw_now(b.w));
    CHECK(qw_alive(a->w,a->id)==qw_alive(b.w,b.id));
    CHECK(r->log.length==b.log.length && same_view(r->view.life ? &r->view:NULL,live(&b.log)));
    for (unsigned i=0;i<b.log.length;i++) {
        const Event *e=&b.log.row[i];
        CHECK(equal(e,&a->log.row[i]) && equal(e,&r->log.row[i]));
        if (e->cmd.op==STEP) {
            unsigned x=b.log.row[i-1].state;
            uint64_t ys=p->m->post[x][e->cmd.input]&p->s->winning;
            CHECK(ys && take_bit(&ys)==e->state);
        }
    }
    qw_free(b.w);
}

static bool command(const Model *m,char *s,Command *c)
{
    *c=(Command){.expected=STATES};
    if (!strcmp(s,"start")) c->op=START;
    else if (!strcmp(s,"end")) c->op=END;
    else {
        c->op=STEP;
        char *colon=strchr(s,':');
        if (colon) {
            *colon=0;
            if (!natural(colon+1,(1u<<m->bits)-1,&c->expected)) return false;
        }
        if (!natural(s,(1u<<m->controls)-1,&c->input)) return false;
    }
    return true;
}

static bool parse(const Model *m,char *op,Transaction *tx)
{
    const char *space=" \t\r\n";
    if (!strcmp(op,"try")) {
        tx->attempt=true;
        op=strtok(NULL,space);
        if (!op) return false;
    }
    if (!strcmp(op,"mark") || !strcmp(op,"restore")) {
        tx->op=!strcmp(op,"mark") ? MARK:RESTORE;
        return !(tx->attempt && tx->op==MARK) && !strtok(NULL,space);
    }
    if (!strcmp(op,"correct")) {
        tx->op=CORRECT;
        char *position=strtok(NULL,space);
        if (!position || !natural(position,MAX_HISTORY,&tx->index) || !tx->index) return false;
        tx->index--;
    } else if (strcmp(op,"batch")) return false;
    for (char *s=strtok(NULL,space);s;s=strtok(NULL,space)) {
        if (tx->length==MAX_HISTORY || !command(m,s,&tx->cmd[tx->length++])) return false;
    }
    return tx->length && (tx->op!=CORRECT || (tx->length==1 && tx->cmd[0].op==STEP));
}

bool commit_trace(const Model *m,const Strategy *s,FILE *input,bool verify,bool quiet)
{
    if (verify) {
        Reference *r=start_reference(m);
        if (!r) return false;
        stop_reference(r);
    }
    unsigned n=1u<<m->bits;
    Program p={.m=m,.s=s,.universe=n==64 ? UINT64_MAX:bit(n)-1};
    snprintf(p.actual,sizeof p.actual,"%s.actual",m->subject);
    snprintf(p.assertion,sizeof p.assertion,"%s.assertion",m->subject);
    Branch a={0};
    Snapshot saved={0};
    Replica consumer={0};
    char *buf=NULL;
    size_t cap=0;
    ssize_t len;
    uint64_t revision=0,identity=0;
    unsigned line=0,refused=0;
    bool ok=build(&p,&a);
    while (ok && (len=getline(&buf,&cap,input))>=0) {
        line++;
        if (memchr(buf,0,len)) { ok=false; break; }
        buf[strcspn(buf,"#")]=0;
        char *op=strtok(buf," \t\r\n");
        if (!op) continue;
        Transaction tx={0};
        if (!parse(m,op,&tx) || revision==UINT64_MAX) { ok=false; break; }
        if (tx.op==MARK) {
            ok=save(&a,&saved);
            if (ok && !quiet) printf("mark revision=%" PRIu64 " bytes=%zu\n",revision,saved.bytes);
            continue;
        }
        uint64_t next=identity,hash=qw_hash(a.w);
        int64_t time=qw_now(a.w);
        size_t old_changes;
        qw_changes(a.w,&old_changes);
        Branch b={0};
        Status status=stage(&p,&a,&saved,&b,&tx,&next);
        if (status==OK) {
            publish(&consumer,&a.log,&b.log,revision,quiet);
            revision++;
            identity=next;
            qw_free(a.w);
            a=b;
        } else {
            int64_t rejected_time=b.w ? qw_now(b.w):0;
            if (b.w) qw_free(b.w);
            size_t current;
            qw_changes(a.w,&current);
            CHECK(qw_hash(a.w)==hash && qw_now(a.w)==time && current==old_changes);
            CHECK(revision==consumer.revision);
            if (status==ERROR || !tx.attempt) {
                fprintf(stderr,"line %u: %s\n",line,error_name[status]);
                ok=false;
            } else if (!quiet) {
                printf("refused=%s candidate_tick=%" PRId64 " revision=%" PRIu64 " tick=%" PRId64 "\n",
                       error_name[status],rejected_time,revision,time);
            }
            refused++;
        }
        if (verify) verify_branch(&p,&a,&consumer);
    }
    ok=ok && !ferror(input);
    if (ok) printf("revisions=%" PRIu64 " tick=%" PRId64 " journal=%u starts=%" PRIu64
                   " live=%" PRIu64 " refused=%u verified=%s\n",
                   revision,qw_now(a.w),a.log.length,identity,live(&a.log) ? live(&a.log)->life:0,
                   refused,verify ? "yes":"no");
    else fprintf(stderr,"authority request refused at line %u\n",line);
    free(saved.data);
    free(buf);
    if (a.w) qw_free(a.w);
    return ok;
}
