#include "timeplan.h"

static const QfNode *field(Profile *p,const char *key)
{
    unsigned id=feat_lookup(p->front,qf_sym(p->front,key));
    return id==QF_BOTTOM ? NULL:node_arc(p->plan->node,id);
}

const char *param(Profile *p,const char *key)
{
    const QfNode *v=field(p,key);
    if (!v || !(v->flags&NF_VALUE) || v->lo!=v->hi || p->front->types.v[v->type].kind!=TK_TEXT) return "";
    Buf b={0};
    qf_string_decode((Sym)(intptr_t)v->lo,&b);
    const char *out=b.len && !memchr(b.s,0,b.len) ? qf_intern(p->front,b.s,b.len):"";
    qf_buf_free(&b);
    return out;
}

bool scalar(Profile *p,const char *key,unsigned max,unsigned *out)
{
    const QfNode *v=field(p,key);
    if (!v || !(v->flags&NF_VALUE) || v->lo!=v->hi || v->lo<0 || v->lo>max) return false;
    *out=v->lo;
    return true;
}

bool natural(const char *s,unsigned max,unsigned *out)
{
    if (!*s) return false;
    uint64_t v=0;
    for (;*s;s++) {
        if (*s<'0' || *s>'9') return false;
        v=v*10+(*s-'0');
        if (v>max) return false;
    }
    *out=v;
    return true;
}

int request(Profile *p)
{
    ssize_t len;
    while ((len=getline(&p->buf,&p->cap,p->file))>=0) {
        p->line++;
        if (memchr(p->buf,0,len)) return -1;
        p->buf[strcspn(p->buf,"#")]=0;
        unsigned n=0;
        for (char *s=strtok(p->buf," \t\r\n");s;s=strtok(NULL," \t\r\n")) {
            if (n==sizeof p->arg/sizeof *p->arg) return -1;
            p->arg[n++]=s;
        }
        if (n) return (int)n;
    }
    return ferror(p->file) ? -1:0;
}

/* A typed plan selects an arithmetic interpretation. No numerical
 * profile silently reinterprets a finite planner declaration. */
int specialized(Front *f,const char *verb,const char *trace,const char *policy,bool verify,bool quiet,unsigned workers)
{
    static const struct { const char *tag; bool (*run)(Profile *); } options[]={
        {"#AffinePlan",affine_plan},{"#WordPlan",word_plan},{"#IntervalPlan",interval_plan},{"#Timeline",time_plan}
    };
    Profile p={.front=f,.verify=verify,.quiet=quiet,.policy=policy};
    bool (*run)(Profile *)=NULL;
    for (unsigned i=0;i<sizeof options/sizeof *options;i++) {
        unsigned t=type_lookup(f,qf_sym(f,options[i].tag));
        if (t==QF_BOTTOM) continue;
        for (unsigned j=0;j<f->insts.n;j++) if (is_subtype(f,f->insts.v[j].node->type,t)) {
            if (run || !structural_only(f,&f->insts.v[j])) {
                fprintf(stderr,"expected a single structural execution profile\n");
                return 1;
            }
            p.plan=&f->insts.v[j];
            run=options[i].run;
        }
    }
    if (!run) return -1;
    if (workers!=1) {
        fprintf(stderr,"this profile requires one worker\n");
        return 1;
    }
    /* A profile cannot silently absorb someone else's declarations. */
    unsigned phen=type_lookup(f,qf_sym(f,"#Phenomenon"));
    unsigned word=type_lookup(f,qf_sym(f,"#Word32"));
    unsigned watch=type_lookup(f,qf_sym(f,"#Watch"));
    for (unsigned i=0;i<f->insts.n;i++) {
        const InstInfo *in=&f->insts.v[i];
        if (in==p.plan) continue;
        if (run==word_plan && word!=QF_BOTTOM && is_subtype(f,in->node->type,word) &&
            !strcmp(in->name,param(&p,"law"))) continue;
        if (run==time_plan) {
            unsigned crossing=type_lookup(f,qf_sym(f,"#Crossing"));
            if (is_subtype(f,in->node->type,crossing) && structural_only(f,in)) continue;
        } else if (run!=word_plan && is_subtype(f,in->node->type,phen)) continue;
        if (run==interval_plan && watch!=QF_BOTTOM && is_subtype(f,in->node->type,watch)) continue;
        fprintf(stderr,"%s: declaration outside this arithmetic profile\n",in->name);
        return 1;
    }
    bool show=!strcmp(verb,"explain");
    if (!show && strcmp(verb,"run")) {
        fprintf(stderr,"use explain or run for this arithmetic profile\n");
        return 1;
    }
    bool opened=!show && trace && strcmp(trace,"-");
    if (!show) {
        p.file=opened ? fopen(trace,"rb"):stdin;
        if (!p.file) { perror(trace); return 1; }
    }
    bool ok=run(&p);
    if (opened) fclose(p.file);
    free(p.buf);
    if (!ok) fprintf(stderr,"line %u: profile or request refused\n",p.line);
    else if (!show) printf("revisions=%" PRIu64 " tick=%" PRIu64 " work=%" PRIu64
        " %s=%" PRIu64 " peak_state=%" PRIu64 " verified=%s\n",
        p.revision,p.tick,p.work,p.snapshots ? "samples":"changes",p.changes,p.peak,verify ? "yes":"no");
    return !ok;
}
