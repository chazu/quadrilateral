#include "profile.h"
#include "../observations/watch.h"
#include <errno.h>

static bool integer(const char *s,int64_t *n)
{
    char *end;
    errno=0;
    intmax_t x=strtoimax(s,&end,10);
    if (errno || end==s || *end || x<Q_FMIN || x>Q_FMAX) return false;
    *n=(int64_t)x;
    return true;
}

static void print(Value v)
{
    char b[128];
    if (v.tag==ABSENT) fputs("absent",stdout);
    else if (v.tag==SYMBOL) fputs(v.symbol,stdout);
    else if (v.tag==FIXED_INTERVAL) printf("[%" PRId64 ",%" PRId64 "]",v.fixed.lo,v.fixed.hi);
    else { qd_format_interval(v.decimal,b,sizeof b); fputs(b,stdout); }
}

static bool run(Profile *p,const Plan *plan,QWorld *w)
{
    Stream s;
    if (!subscribe(&s,plan,w)) return false;
    View replica=s.last;
    bool full=!strcmp(p->policy,"continuous");
    if (full) qw_log_changes(w,false);
    p->peak=sizeof s+sizeof replica+sizeof(Frame);
    int n;
    while ((n=request(p))>0) {
        if (n==5 && !strcmp(p->arg[0],"set")) {
            const QiCell *input=NULL;
            for (unsigned i=0;i<plan->ir->ncells;i++)
                if (!strcmp(plan->ir->cells[i].path,p->arg[1])) input=&plan->ir->cells[i];
            QInterval v;
            if (!input || input->inner || input->derived || input->domain!=QI_INTERVAL ||
                strcmp(plan->ir->kinds[input->kind].name,p->arg[2]) ||
                !integer(p->arg[3],&v.lo) || !integer(p->arg[4],&v.hi) || !qi_valid(v)) return false;
            if (qw_input(w,input->path,v)!=QW_OK) { fprintf(stderr,"%s\n",qw_error(w)); return false; }
        } else if (n!=1 || strcmp(p->arg[0],"read")) return false;
        Frame frame=sample(&s,full);
        CHECK(apply_frame(&replica,&frame));
        p->work+=frame.reads;
        p->revision++;
        p->changes+=frame.count;
        if (p->verify) for (unsigned i=0;i<plan->count;i++) {
            const Watch *a=&plan->watch[i];
            Value v=replica.values[i];
            if (a->mode==QUANTA) {
                QInterval x=qw_get(w,a->path);
                CHECK(v.tag==FIXED_INTERVAL && x.lo==v.fixed.lo && x.hi==v.fixed.hi);
            } else if (a->mode==DECIMAL)
                CHECK(v.tag==DECIMAL_INTERVAL && qd_iv_eq(qw_get_dec(w,a->path),v.decimal));
            else {
                const char *name[]={NULL,"false","true","unknown"};
                CHECK(v.tag==SYMBOL && !strcmp(v.symbol,name[qw_get_set(w,a->path)]));
            }
        }
        if (!p->quiet) {
            printf("@%" PRIu64 " reads=%u changed=%u\n",p->revision,frame.reads,frame.count);
            for (unsigned j=0;j<frame.count;j++) {
                const Watch *a=&plan->watch[frame.pair[j].key];
                printf("%s ",a->key);
                print(frame.pair[j].remove);
                fputs(" -> ",stdout);
                print(frame.pair[j].add);
                putchar('\n');
            }
        }
        qw_changes_discard(w,UINT64_MAX);
    }
    return n==0;
}

bool interval_plan(Profile *p)
{
    if (strcmp(p->policy,"auto") && strcmp(p->policy,"continuous") &&
        strcmp(p->policy,"incremental")) return false;
    Front *f=p->front;
    QIr *ir=qf_elaborate(f,NULL);
    if (!ir) { diagnostics(f); return false; }
    Plan plan;
    QWorld *w=NULL;
    bool ok=compile_plan(f,ir,&plan) && !ir->nkernels && !ir->nops && !ir->nmaps;
    for (unsigned i=0;ok && i<plan.count;i++) {
        const Watch *a=&plan.watch[i];
        ok=!a->lifetime && (a->mode==QUANTA || a->mode==DECIMAL || a->mode==TRUTH);
        if (ok && !p->file) {
            printf("watch %s path=%s resolution=%s reads",a->key,a->path,
                   a->mode==QUANTA ? "quanta":a->mode==DECIMAL ? "decimal":"truth");
            for (unsigned j=0;j<ir->ncells;j++) if (((a->bases>>j)&1) && !ir->cells[j].derived)
                printf(" %s",ir->cells[j].path);
            putchar('\n');
        }
    }
    if (ok && p->file)
        ok=qi_instantiate(ir,1,NULL,&w,NULL)==QW_OK && qw_run(w,0)==QW_OK && run(p,&plan,w);
    qw_free(w);
    qi_free(ir);
    return ok;
}
