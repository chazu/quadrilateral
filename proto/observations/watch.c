#include "watch.h"
#include "check.h"
#define BIT(i) (UINT64_C(1) << (i))

static const char *field(Front *f, const QfNode *node, const char *name)
{
    uint32_t key=feat_lookup(f,qf_sym(f,name));
    if (key==QF_BOTTOM) return NULL;
    const QfNode *v=node_arc(node,key);
    if (!v || !(v->flags & NF_VALUE) || f->types.v[v->type].kind!=TK_TEXT || v->lo!=v->hi) return NULL;
    Buf b={0};
    qf_string_decode((Sym)(intptr_t)v->lo,&b);
    Sym s=b.len ? qf_intern(f,b.s,b.len) : NULL;
    qf_buf_free(&b);
    return s;
}

/* Follow every propagator that may narrow the result. Read-only
 * operands are dependencies, but cannot initiate a reverse traversal.
 * Include inactive alternatives, so either side of a rebind is covered. */
static void dependencies(const QIr *ir, Watch *w)
{
    uint64_t old, props=0;
    do {
        old=w->bases;
        for (uint32_t i=0; i<ir->ndeps; i++) {
            QiDep d=ir->deps[i];
            if (d.kernel || d.use!=QI_NARROWS || !(old & BIT(d.cell))) continue;
            props |= BIT(d.node);
            const QiProp *p=&ir->props[d.node];
            if (p->model != QI_NONE) w->models |= BIT(p->mphen);
            if (p->cover) w->refresh=true;
        }
        for (uint32_t i=0; i<ir->ndeps; i++) {
            QiDep d=ir->deps[i];
            if (!d.kernel && (props & BIT(d.node))) w->bases |= BIT(d.cell);
        }
    } while (old!=w->bases);
    /* A kernel can narrow even an input slot. Operations can cover a
     * law, so the remaining propagators alone cannot certify reuse. */
    for (unsigned i=0;i<ir->ndeps;i++)
        if (ir->deps[i].kernel && (w->bases&BIT(ir->deps[i].cell))) w->refresh=true;
    for (unsigned i=0;i<ir->nops;i++) {
        const QiOpUse *op=&ir->ops[i];
        if (op->why) continue;
        for (unsigned j=0;j<op->nbinds;j++)
            if (op->binds[j].role==QK_OUT && (w->bases&BIT(op->binds[j].cell))) w->refresh=true;
    }
}

static bool coordinate(const QIr *ir,Watch *w,const char *path,const char *kind)
{
    unsigned index=QI_NONE;
    for (unsigned i=0;i<ir->ncells;i++) if (!strcmp(ir->cells[i].path,path)) index=i;
    for (unsigned i=0;i<ir->naliases;i++) if (!strcmp(ir->aliases[i].path,path)) index=ir->aliases[i].cell;
    if (index==QI_NONE || ir->cells[index].inner) return false;
    const QiCell *c=&ir->cells[index];
    if (w->mode==TRUTH) {
        if (c->domain!=QI_SET || strcmp(ir->enums[c->kind].name,"bool")) return false;
    } else if (c->domain==QI_SET || !kind || strcmp(ir->kinds[c->kind].name,kind)) return false;
    if (!w->bases) w->index=index;
    w->bases|=BIT(index);
    return true;
}

static const char *suffix(const QIr *ir,const QiPort *p,const char *path)
{
    const char *owner=ir->phens[p->phen].name;
    size_t n=strlen(owner), m=strlen(p->name);
    if (strncmp(path,owner,n) || path[n]!='.') return NULL;
    path+=n+1;
    return !strncmp(path,p->name,m) && path[m]=='.' ? path+m:NULL;
}

/* Resolve one connected port and one active-model selection, in that
 * order. Include every possible target in the dependency closure. */
static bool resolve_value(Front *f,const QIr *ir,Watch *w,const char *path,const char *kind)
{
    char target[512];
    if (strlen(path)>=sizeof target) return false;
    for (unsigned i=0;i<ir->nports;i++) {
        const QiPort *p=&ir->ports[i];
        const char *rest=suffix(ir,p,path);
        if (p->state!=QI_PORT_CONNECTED || !rest) continue;
        int n=snprintf(target,sizeof target,"%s%s",p->target,rest);
        if (n<=0 || (size_t)n>=sizeof target) return false;
        path=qf_sym(f,target);
        break;
    }
    w->path=path;
    for (unsigned i=0;i<ir->nports;i++) {
        const QiPort *p=&ir->ports[i];
        const char *rest=suffix(ir,p,path);
        if (p->state!=QI_PORT_MODEL || !rest) continue;
        w->models|=BIT(p->phen);
        for (unsigned m=0;m<ir->phens[p->phen].nmodels;m++) {
            int n=snprintf(target,sizeof target,"%s%s",p->targets[m],rest);
            if (n<=0 || (size_t)n>=sizeof target || !coordinate(ir,w,target,kind)) return false;
        }
        break;
    }
    if (!w->bases && !coordinate(ir,w,path,kind)) return false;
    dependencies(ir,w);
    return true;
}

static bool resolve(Front *f,const QIr *ir,Watch *w,const QfNode *node)
{
    const char *mode=field(f,node,"mode"), *path=field(f,node,"path");
    if (!mode || !path) return false;
    if (!strcmp(mode,"truth") || !strcmp(mode,"quanta") || !strcmp(mode,"decimal")) {
        w->mode=!strcmp(mode,"truth") ? TRUTH:!strcmp(mode,"quanta") ? QUANTA:DECIMAL;
        return resolve_value(f,ir,w,path,field(f,node,"kind"));
    } else if (!strcmp(mode,"model")) {
        for (uint32_t i=0; i<ir->nphens; i++) if (!strcmp(ir->phens[i].name,path) && ir->phens[i].nmodels) {
            w->mode=MODEL_NAME;
            w->index=i;
            w->models=BIT(i);
            return true;
        }
    } else if (!strcmp(mode,"binding")) {
        for (uint32_t i=0; i<ir->nports; i++) {
            const QiPort *p=&ir->ports[i];
            const char *owner=ir->phens[p->phen].name;
            size_t n=strlen(owner);
            if (p->state!=QI_PORT_MODEL || strncmp(path,owner,n) || path[n]!='.' ||
                strcmp(path+n+1,p->name)) continue;
            w->mode=BINDING;
            w->index=i;
            w->models=BIT(p->phen);
            return true;
        }
    }
    return false;
}

bool compile_plan(Front *f, const QIr *ir, Plan *out)
{
    uint32_t type=type_lookup(f,qf_sym(f,"#Watch"));
    if (type==QF_BOTTOM || ir->ncells>MAX_DEP || ir->nprops>MAX_DEP ||
        ir->nphens>MAX_DEP) return false;
    uint32_t guard=type_lookup(f,qf_sym(f,"#WhileAlive"));
    Plan p={.ir=ir};
    for (size_t i=0; i<f->insts.n; i++) {
        InstInfo *in=&f->insts.v[i];
        if (!is_subtype(f,in->node->type,type)) continue;
        if (!structural_only(f,in)) return false;
        Watch w={.key=in->name};
        if (guard!=QF_BOTTOM && is_subtype(f,in->node->type,guard)) {
            w.lifetime=field(f,in->node,"lifetime");
            if (!w.lifetime) return false;
        }
        if (p.count==MAX_WATCH || !resolve(f,ir,&w,in->node)) return false;
        unsigned j=p.count++;
        while (j && strcmp(w.key,p.watch[j-1].key)<0) {
            p.watch[j]=p.watch[j-1];
            j--;
        }
        p.watch[j]=w;
    }
    *out=p;
    return p.count>0;
}

bool subscribe(Stream *s, const Plan *plan, QWorld *w)
{
    /* Local to this single-threaded experiment. Each new subscription
     * starts a separate revision sequence, even on the same plan. */
    static uint64_t serial;
    CHECK(serial<UINT64_MAX);
    Stream built={.world=w,.last={.plan=plan}};
    for (unsigned i=0;i<plan->count;i++) {
        const char *key=plan->watch[i].lifetime;
        if (key && qw_find_phenomenon(w,key,&built.guard[i])!=QW_OK) return false;
    }
    built.last.subscription=++serial;
    *s=built;
    qw_log_changes(w,true);
    return true;
}

void index_cells(Stream *s)
{
    const QIr *ir=s->last.plan->ir;
    for (unsigned i=0;i<MAX_DEP;i++) s->ir_index[i]=QI_NONE;
    for (unsigned i=0;i<ir->ncells;i++) {
        WORLD(qw_find(s->world,ir->cells[i].path,&s->cells[i]));
        if (s->cells[i]<MAX_DEP) s->ir_index[s->cells[i]]=i;
    }
    s->indexed=true;
}

static Value symbol(const char *s) { return (Value){.tag=SYMBOL,.symbol=s}; }

static Value read_value(const Stream *s, const Watch *w)
{
    const QIr *ir=s->last.plan->ir;
    if (w->mode==QUANTA) return (Value){.tag=FIXED_INTERVAL,.fixed=qw_get(s->world,w->path)};
    if (w->mode==DECIMAL) return (Value){.tag=DECIMAL_INTERVAL,.decimal=qw_get_dec(s->world,w->path)};
    if (w->mode==TRUTH) {
        static const char *const truth[] = {NULL,"false","true","unknown"};
        uint64_t mask=s->indexed && !w->models ? qn_get_set(qw_net(s->world),s->cells[w->index])
                                               : qw_get_set(s->world,w->path);
        CHECK(mask && mask<=3);
        return symbol(truth[mask]);
    }
    if (w->mode==MODEL_NAME) return symbol(s->active[w->index]);
    const QiPort *p=&ir->ports[w->index];
    const QiPhen *ph=&ir->phens[p->phen];
    for (uint32_t i=0; i<ph->nmodels; i++)
        if (!strcmp(ph->models[i],s->active[p->phen])) return symbol(p->targets[i]);
    CHECK(0);
    return (Value){0};
}

static bool equal(Value a,Value b)
{
    if (a.tag!=b.tag) return false;
    switch (a.tag) {
    case ABSENT: return true;
    case SYMBOL: return a.symbol && b.symbol && !strcmp(a.symbol,b.symbol);
    case FIXED_INTERVAL: return a.fixed.lo==b.fixed.lo && a.fixed.hi==b.fixed.hi;
    case DECIMAL_INTERVAL: return qd_iv_eq(a.decimal,b.decimal);
    }
    return false;
}

Frame sample(Stream *s, bool resync)
{
    return sample_selected(s,BIT(s->last.plan->count)-1,resync);
}

Frame sample_selected(Stream *s, uint64_t enabled, bool resync)
{
    return sample_retained(s,enabled,resync,0);
}

Frame sample_retained(Stream *s,uint64_t enabled,bool resync,uint64_t discarded)
{
    View *v=&s->last;
    CHECK(enabled < BIT(v->plan->count));
    for (unsigned i=0;i<v->plan->count;i++)
        if (v->plan->watch[i].lifetime && !qw_alive(s->world,s->guard[i])) enabled&=~BIT(i);
    const QIr *ir=v->plan->ir;
    Frame frame={.plan=v->plan,.subscription=v->subscription,.enabled=enabled,.previous=v->revision,.revision=v->revision+1,.time=qw_now(s->world)};
    size_t n;
    const QwChange *changes=qw_changes(s->world,&n);
    uint64_t bases=0, models=0;
    uint64_t epoch=qn_epoch(qw_net(s->world));
    resync |= !v->revision || epoch<s->epoch || discarded>s->epoch;
    /* The log is ordered by epoch. Compaction moves indices even when
     * the length at the next sample happens to be identical. */
    size_t first=0,end=n;
    while (first<end) {
        size_t mid=first+(end-first)/2;
        if (changes[mid].epoch<=s->epoch) first=mid+1;
        else end=mid;
    }
    for (size_t i=first; !resync && i<n; i++) {
        uint32_t c;
        if (s->indexed && changes[i].cell<MAX_DEP) c=s->ir_index[changes[i].cell];
        else {
            const char *path=qw_cell_path(s->world,changes[i].cell);
            c=0;
            while (c<ir->ncells && strcmp(ir->cells[c].path,path)) c++;
        }
        if (c>=ir->ncells) resync=true;
        else bases |= BIT(c);
    }
    frame.resync=resync;
    s->epoch=epoch;
    for (uint32_t i=0; i<ir->nphens; i++) if (ir->phens[i].nmodels) {
        QwPhen p;
        WORLD(qw_find_phenomenon(s->world,ir->phens[i].name,&p));
        const char *active=qw_active_model(s->world,p);
        CHECK(active);
        if (!s->active[i] || strcmp(active,s->active[i])) models |= BIT(i);
        s->active[i]=active;
    }
    for (unsigned i=0; i<v->plan->count; i++) {
        const Watch *w=&v->plan->watch[i];
        Value after={0};
        if (enabled & BIT(i)) {
            if (v->values[i].tag && !resync && !w->refresh && !(w->bases & bases) && !(w->models & models)) continue;
            after=read_value(s,w);
            CHECK(after.tag);
            frame.reads++;
            if (equal(v->values[i],after)) continue;
        } else if (!v->values[i].tag) continue;
        unsigned j=frame.count++;
        frame.pair[j].key=i;
        frame.pair[j].remove=v->values[i];
        frame.pair[j].add=after;
    }
    CHECK(apply_frame(v,&frame));
    return frame;
}

static bool accepts(const Plan *p,unsigned key,Value record)
{
    if (!record.tag) return true;
    const Watch *w=&p->watch[key];
    if (w->mode==QUANTA) return record.tag==FIXED_INTERVAL && qi_valid(record.fixed);
    if (w->mode==DECIMAL) return record.tag==DECIMAL_INTERVAL && qd_iv_valid(record.decimal);
    if (record.tag!=SYMBOL || !record.symbol) return false;
    const char *value=record.symbol;
    if (w->mode==TRUTH)
        return !strcmp(value,"true") || !strcmp(value,"false") || !strcmp(value,"unknown");
    const QiPort *port=w->mode==BINDING ? &p->ir->ports[w->index]:NULL;
    const QiPhen *owner=&p->ir->phens[port ? port->phen:w->index];
    for (unsigned i=0;i<owner->nmodels;i++)
        if (!strcmp(value,port ? port->targets[i]:owner->models[i])) return true;
    return false;
}

bool apply_frame(View *v, const Frame *frame)
{
    if (!frame->subscription || v->subscription!=frame->subscription ||
        (!frame->resync && frame->time<v->time) || !v->plan || v->plan!=frame->plan || frame->previous!=v->revision ||
        !frame->revision || frame->revision!=v->revision+1 || frame->count>v->plan->count ||
        frame->enabled>=BIT(v->plan->count)) return false;
    View next=*v;
    for (unsigned j=0; j<frame->count; j++) {
        unsigned i=frame->pair[j].key;
        if (i>=v->plan->count || (j && frame->pair[j-1].key>=i)) return false;
        Value old=frame->pair[j].remove, add=frame->pair[j].add;
        if (!accepts(v->plan,i,old) || !accepts(v->plan,i,add)) return false;
        if (equal(old,add) || !equal(old,v->values[i])) return false;
        next.values[i]=add.tag ? add:(Value){0};
    }
    for (unsigned i=0; i<v->plan->count; i++)
        if (!!next.values[i].tag != !!(frame->enabled & BIT(i))) return false;
    next.enabled=frame->enabled;
    next.revision=frame->revision;
    next.time=frame->time;
    *v=next;
    return true;
}
