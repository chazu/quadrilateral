#include "relate.h"
#include "fidelity.h"

static const char profile[] =
#include "plan_schema.h"
;

/* Profile types are ordinary declarations. Keep the program source in
 * diagnostics and accept no implicit truncation of paths or files. */
Front *open_program(const char *file)
{
    enum { LIMIT=1<<20 };
    FILE *input=fopen(file,"rb");
    if (!input) { perror(file); return NULL; }
    char *src=malloc(LIMIT+1);
    CHECK(src);
    size_t n=fread(src,1,LIMIT+1,input);
    bool ok=n<=LIMIT && !ferror(input) && !memchr(src,0,n);
    fclose(input);
    if (!ok) {
        fprintf(stderr,"%s: expected text at most %u bytes\n",file,LIMIT);
        free(src);
        return NULL;
    }
    src[n]=0;
    Front *f=qf_new();
    const char *names[]={"proto/plan/schema.quad",file},*text[]={profile,src};
    if (!qf_load(f,names,text,2)) {
        diagnostics(f);
        qf_free(f);
        f=NULL;
    }
    free(src);
    return f;
}

bool compile_model(Model *m,const char *file)
{
    Front *f=open_program(file);
    return f && compile_boolean(m,f);
}

static const QfNode *field(Front *f,const QfNode *node,const char *label)
{
    unsigned k=feat_lookup(f,qf_sym(f,label));
    return k==QF_BOTTOM ? NULL:node_arc(node,k);
}

const char *plan_text(Front *f,const QfNode *n,const char *name)
{
    const QfNode *v=field(f,n,name);
    if (!v || !(v->flags&NF_VALUE) || v->lo!=v->hi || f->types.v[v->type].kind!=TK_TEXT) return "";
    Buf b={0};
    qf_string_decode((Sym)(intptr_t)v->lo,&b);
    const char *s=b.len && !memchr(b.s,0,b.len) ? qf_intern(f,b.s,b.len):"";
    qf_buf_free(&b);
    return s;
}

static bool number(Front *f,const QfNode *node,const char *name,unsigned high,unsigned *out)
{
    const QfNode *v=field(f,node,name);
    if (!v || !(v->flags&NF_VALUE) || v->lo!=v->hi || v->lo<0 || v->lo>high) return false;
    *out=(unsigned)v->lo;
    return true;
}

static bool bind(const Model *m,const InstInfo *in,const char *key,Field *out)
{
    Front *f=m->front;
    const QIr *ir=m->ir;
    const QfNode *v=field(f,in->node,key);
    unsigned cell=QI_NONE;
    if (v && (v->flags&NF_VALUE) && v->lo==v->hi && f->types.v[v->type].kind==TK_TEXT) {
        Buf path={0};
        qf_string_decode((Sym)(intptr_t)v->lo,&path);
        if (path.len && !memchr(path.s,0,path.len)) {
            for (unsigned i=0;i<ir->ncells;i++)
                if (!strcmp(ir->cells[i].path,path.s)) cell=i;
            for (unsigned i=0;i<ir->naliases;i++)
                if (!strcmp(ir->aliases[i].path,path.s)) cell=ir->aliases[i].cell;
        }
        qf_buf_free(&path);
    }
    if (cell==QI_NONE || ir->cells[cell].inner) {
        fprintf(stderr,"%s.%s: expected a resolved, named Boolean cell or alias\n",in->name,key);
        return false;
    }
    *out=(Field){in->name,cell};
    return true;
}

static bool refuse(const char *name,const char *why)
{
    fprintf(stderr,"%s: %s\n",name,why);
    return false;
}

static int compare(const void *a,const void *b)
{
    const InstInfo *const *x=a, *const *y=b;
    return strcmp((*x)->name,(*y)->name);
}

static bool roles(Model *m,const InstInfo **order)
{
    enum { SIZE, REG, CMD, VIEW, SENSOR, PHEN, FACT, RULE, REP, INV, AUTH, N };
    const char *tags[]={"#Population","#Register","#Command","#Observe","#Reading","#Phenomenon","#Fact","#Rule","#Representation","#Invariant","#Authority"};
    Front *f=m->front;
    unsigned type[N];
    for (unsigned i=0;i<N;i++) {
        type[i]=type_lookup(f,qf_sym(f,tags[i]));
        if (type[i]==QF_BOTTOM) return refuse(tags[i],"missing profile type");
    }
    unsigned fixed=0,ones=0;
    uint64_t given=0;
    for (size_t j=0;j<f->insts.n;j++) order[j]=&f->insts.v[j];
    qsort(order,f->insts.n,sizeof *order,compare);
    for (size_t j=0;j<f->insts.n;j++) {
        const InstInfo *in=order[j];
        const QfNode *obj=in->node;
        unsigned role=N;
        for (unsigned i=0;i<N;i++) if (is_subtype(f,obj->type,type[i])) {
            if (role!=N) return refuse(in->name,"conflicting profile roles");
            role=i;
        }
        if (role==PHEN) continue;
        if (role==N) return refuse(in->name,"unrecognized instance in this profile");
        if (!structural_only(f,in))
            return refuse(in->name,"put equations on the phenomenon, not on role declarations");
        if (role==RULE || role==FACT || role==REP || role==INV) continue;
        Field *axis=NULL;
        switch (role) {
        case AUTH:
            if (m->subject || strcmp(plan_text(f,obj,"inputs"),"all") ||
                strcmp(plan_text(f,obj,"reads"),"state") || strcmp(plan_text(f,obj,"choose"),"successor") ||
                strcmp(plan_text(f,obj,"publish"),"batch") || strlen(in->name)>480)
                return refuse(in->name,"expected one full-state authority over successors for all inputs with batch publication");
            m->subject=in->name;
            break;
        case SIZE:
            if (m->lanes) return refuse(in->name,"multiple populations");
            if (!number(f,obj,"lanes",MAX_LANES,&m->lanes) || !m->lanes ||
                !number(f,obj,"history",MAX_HISTORY,&m->capacity))
                return refuse(in->name,"expected lanes in 1..1048576 and history in 0..256");
            break;
        case REG: {
            unsigned k=m->bits;
            if (k==REGISTERS) return refuse(in->name,"at most six registers");
            axis=&m->before[k];
            if (!bind(m,in,"before",axis) || !bind(m,in,"after",&m->after[k])) return false;
            const QfNode *start=field(f,obj,"initial");
            if (!start) return refuse(in->name,"missing initial domain");
            if (start->type!=f->tbool) {
                const char *v=f->types.v[start->type].name;
                if (strcmp(v,"true") && strcmp(v,"false")) return refuse(in->name,"invalid initial domain");
                fixed|=1u<<k;
                if (!strcmp(v,"true")) ones|=1u<<k;
            }
            m->bits++;
            break;
        }
        case CMD:
            if (m->controls==CONTROLS) return refuse(in->name,"at most three command bits");
            axis=&m->command[m->controls++];
            if (!bind(m,in,"path",axis)) return false;
            break;
        case VIEW:
            if (m->outputs==OUTPUTS) return refuse(in->name,"at most six query fields");
            if (!bind(m,in,"path",&m->observe[m->outputs++])) return false;
            break;
        case SENSOR:
            if (m->readings++) return refuse(in->name,"at most one external reading");
            if (!bind(m,in,"path",&m->sensor)) return false;
            break;
        }
        if (axis) {
            if (given&bit(axis->cell)) return refuse(in->name,"ambiguous input axis");
            given|=bit(axis->cell);
        }
    }
    if (!m->lanes || !m->bits || !m->outputs)
        return refuse("plan","declare one population, registers and at least one observation");
    for (unsigned x=0;x<(1u<<m->bits);x++) if ((x&fixed)==ones) m->initial|=bit(x);
    return true;
}

static uint64_t scope(const Field *fields,unsigned n)
{
    uint64_t mask=0;
    for (unsigned i=0;i<n;i++) mask|=bit(fields[i].cell);
    return mask;
}

/* Map a projected table's IR ordering to the role ordering. A query
 * can name the same cell more than once or through different aliases. */
static unsigned tuple(uint64_t keep,unsigned row,const Field *fields,unsigned n)
{
    unsigned result=0;
    for (unsigned i=0;i<n;i++) {
        unsigned pos=(unsigned)__builtin_popcountll(keep&(bit(fields[i].cell)-1));
        result|=(row>>pos&1)<<i;
    }
    return result;
}

static void fix(uint8_t *domains,const Field *fields,unsigned n,unsigned value)
{
    for (unsigned i=0;i<n;i++) domains[fields[i].cell]=1u<<(value>>i&1);
}

static bool project_law(Model *m)
{
    uint64_t outputs=scope(m->observe,m->outputs)|scope(&m->sensor,m->readings);
    uint64_t next=scope(m->after,m->bits);
    Projection *q=project(m->ir,outputs), *r=project(m->ir,next);
    bool ok=false;
    if (!q || !r) {
        refuse("plan","unsupported Boolean relation or elimination scope above eight cells");
        goto done;
    }
    m->work=gates(q)+gates(r);
    m->width=width(q)>width(r) ? width(q):width(r);
    for (unsigned x=0;x<(1u<<m->bits);x++) {
        uint8_t domains[BOOL_CELLS];
        memset(domains,3,sizeof domains);
        fix(domains,m->before,m->bits,x);
        evaluate(q,domains);
        unsigned matches=0;
        for (unsigned i=0;i<(1u<<__builtin_popcountll(outputs));i++) if (answer(q,i).count) {
            m->value[x]=tuple(outputs,i,m->observe,m->outputs);
            m->reading[x]=tuple(outputs,i,&m->sensor,m->readings);
            matches++;
        }
        if (matches>1) {
            fprintf(stderr,"state %u: query or reading is not a function of the current state\n",x);
            goto done;
        }
        if (matches) m->filter[m->reading[x]]|=bit(x);
        for (unsigned u=0;u<(1u<<m->controls);u++) {
            fix(domains,m->command,m->controls,u);
            evaluate(r,domains);
            for (unsigned i=0;i<(1u<<__builtin_popcountll(next));i++) if (answer(r,i).count)
                m->post[x][u]|=bit(tuple(next,i,m->after,m->bits));
            if (!m->post[x][u] && !m->subject) {
                fprintf(stderr,"state %u command %u: missing successor, expected a total relation\n",x,u);
                goto done;
            }
        }
    }
    ok=true;
done:
    if (q) release(q);
    if (r) release(r);
    return ok;
}

bool compile_source(Model *m,const char *file,const char *src)
{
    *m=(Model){.front=qf_new()};
    const char *names[]={"proto/plan/schema.quad",file}, *text[]={profile,src};
    if (!qf_load(m->front,names,text,2)) {
        diagnostics(m->front);
        qf_free(m->front);
        return false;
    }
    return compile_boolean(m,m->front);
}

bool compile_boolean(Model *m,Front *f)
{
    *m=(Model){.front=f};
    m->ir=qf_elaborate(m->front,NULL);
    if (!m->ir) diagnostics(m->front);
    else if (m->ir->ncells>BOOL_CELLS || m->ir->nprops>128) {
        free_model(m);
        return refuse("plan","at most 60 Boolean cells and 128 propagators");
    }
    const InstInfo **order=calloc(m->front->insts.n+1,sizeof *order);
    CHECK(order);
    bool ok=m->ir && roles(m,order) && project_law(m) && compile_rules(m,order) && compile_fidelity(m,order);
    if (ok && m->subject && (m->lanes!=1 || !m->capacity || (m->initial&(m->initial-1)) ||
        m->readings || m->rules || m->fidelity))
        ok=refuse(m->subject,"authority requires one known seed, one lane, a journal and no readings, rules or fidelity maps");
    free(order);
    if (ok) return true;
    free_model(m);
    return false;
}

void free_model(Model *m)
{
    free(m->rules);
    free(m->fidelity);
    qi_free(m->ir);
    qf_free(m->front);
}
