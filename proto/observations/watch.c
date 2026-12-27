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
    w->bases=BIT(w->index);
    do {
        old=w->bases;
        for (uint32_t i=0; i<ir->ndeps; i++) {
            QiDep d=ir->deps[i];
            if (d.kernel || d.use!=QI_NARROWS || !(old & BIT(d.cell))) continue;
            props |= BIT(d.node);
            const QiProp *p=&ir->props[d.node];
            if (p->model != QI_NONE) w->models |= BIT(p->mphen);
        }
        for (uint32_t i=0; i<ir->ndeps; i++) {
            QiDep d=ir->deps[i];
            if (!d.kernel && (props & BIT(d.node))) w->bases |= BIT(d.cell);
        }
    } while (old!=w->bases);
}

static bool resolve(const QIr *ir, Watch *w, const char *mode, const char *path)
{
    if (!mode || !path) return false;
    if (!strcmp(mode,"truth")) {
        for (uint32_t i=0; i<ir->ncells; i++) {
            const QiCell *c=&ir->cells[i];
            if (strcmp(c->path,path)) continue;
            if (c->inner || c->domain!=QI_SET || strcmp(ir->enums[c->kind].name,"bool")) return false;
            w->mode=TRUTH;
            w->index=i;
            dependencies(ir,w);
            return true;
        }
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
    /* Covered laws and arbitrary narrowing kernels require their own
     * dependency contracts. Fail closed for this prototype. */
    if (type==QF_BOTTOM || ir->ncells>MAX_DEP || ir->nprops>MAX_DEP ||
        ir->nphens>MAX_DEP || ir->nkernels || ir->nops) return false;
    Plan p={.ir=ir};
    for (size_t i=0; i<f->insts.n; i++) {
        InstInfo *in=&f->insts.v[i];
        if (!is_subtype(f,in->node->type,type)) continue;
        Watch w={.key=in->name};
        if (p.count==MAX_WATCH || !resolve(ir,&w,field(f,in->node,"mode"),field(f,in->node,"path"))) return false;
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

void subscribe(Stream *s, const Plan *plan, QWorld *w)
{
    /* Local to this single-threaded experiment. Each new subscription
     * starts a separate revision sequence, even on the same plan. */
    static uint64_t serial;
    CHECK(serial<UINT64_MAX);
    *s=(Stream){.world=w,.last={.plan=plan,.subscription=++serial}};
    qw_log_changes(w,true);
}

static const char *read_value(const Stream *s, const Watch *w)
{
    const QIr *ir=s->last.plan->ir;
    if (w->mode==TRUTH) {
        static const char *const truth[] = {NULL,"false","true","unknown"};
        uint64_t mask=qw_get_set(s->world,ir->cells[w->index].path);
        CHECK(mask && mask<=3);
        return truth[mask];
    }
    if (w->mode==MODEL_NAME) return s->active[w->index];
    const QiPort *p=&ir->ports[w->index];
    const QiPhen *ph=&ir->phens[p->phen];
    for (uint32_t i=0; i<ph->nmodels; i++)
        if (!strcmp(ph->models[i],s->active[p->phen])) return p->targets[i];
    return NULL;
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
        const char *path=qw_cell_path(s->world,changes[i].cell);
        uint32_t c=0;
        while (c<ir->ncells && strcmp(ir->cells[c].path,path)) c++;
        if (c==ir->ncells) resync=true;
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
        const char *after=NULL;
        if (enabled & BIT(i)) {
            if (v->values[i] && !resync && !(w->bases & bases) && !(w->models & models)) continue;
            after=read_value(s,w);
            CHECK(after);
            frame.reads++;
            if (v->values[i] && !strcmp(v->values[i],after)) continue;
        } else if (!v->values[i]) continue;
        unsigned j=frame.count++;
        frame.pair[j].key=i;
        frame.pair[j].remove=v->values[i];
        frame.pair[j].add=after;
    }
    CHECK(apply_frame(v,&frame));
    return frame;
}

static bool accepts(const Plan *p,unsigned key,const char *value)
{
    if (!value) return true;
    const Watch *w=&p->watch[key];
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
        const char *old=frame->pair[j].remove;
        const char *add=frame->pair[j].add;
        if (!accepts(v->plan,i,add)) return false;
        if ((!old && !add) || (old && add && !strcmp(old,add))) return false;
        if (!!old!=!!v->values[i] || (old && strcmp(old,v->values[i]))) return false;
        next.values[i]=frame->pair[j].add;
    }
    for (unsigned i=0; i<v->plan->count; i++)
        if (!!next.values[i] != !!(frame->enabled & BIT(i))) return false;
    next.enabled=frame->enabled;
    next.revision=frame->revision;
    next.time=frame->time;
    *v=next;
    return true;
}
