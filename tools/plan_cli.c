#include "plan_cli.h"
#include "quad/fidelity.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>

static bool number(const char *s, size_t n, uint32_t max, uint32_t *out)
{
    uint64_t value = 0;
    if (!n) return false;
    for (size_t j = 0; j < n; j++) {
        if (s[j] < '0' || s[j] > '9') return false;
        value = value*10 + (s[j]-'0');
        if (value > max) return false;
    }
    *out = (uint32_t)value;
    return true;
}

static bool bits(const char *s, size_t n, unsigned width, QpBits *out)
{
    if (n == 1 && *s == '?') { *out = (QpBits){0}; return true; }
    const char *slash = memchr(s,'/',n);
    uint32_t value, mask = (1u<<width)-1, known = mask;
    size_t len = slash ? (size_t)(slash-s) : n;
    if (!number(s,len,mask,&value)) return false;
    if (slash && !number(slash+1,n-len-1,mask,&known)) return false;
    if (value & ~known) return false;
    *out = (QpBits){value,known};
    return true;
}

static bool packet(const QiRelation *r, const char *s, QpEvidence *out)
{
    const char *sep = strchr(s,':');
    *out = (QpEvidence){0};
    if (!bits(s,sep ? (size_t)(sep-s) : strlen(s),r->commands,&out->command)) return false;
    return !sep || (r->readings && bits(sep+1,strlen(sep+1),r->readings,&out->reading));
}

static bool states(const QiRelation *r, const char *s, uint64_t *set)
{
    if (!s) return true;
    if (!strcmp(s,"*")) { *set = qp_universe(r); return true; }
    uint32_t x;
    if (!number(s,strlen(s),(1u<<r->registers)-1,&x)) return false;
    *set = UINT64_C(1) << x;
    return true;
}

static void tuples(const QIr *ir, uint64_t rows, unsigned fields)
{
    const QiRelation *r = ir->relation;
    while (rows) {
        unsigned v = __builtin_ctzll(rows);
        rows &= rows-1;
        printf("tuple");
        for (unsigned j = 0; j < r->outputs; j++)
            if (fields & (1u<<j)) printf(" %s=%u",ir->observations[r->field[j]].name,(v>>j)&1);
        putchar('\n');
    }
}

static int trace(const QIr *ir, const PlanArgs *opt);

int plan_run(const QIr *ir, const PlanArgs *opt)
{
    const QiRelation *r = ir->relation;
    if (!r) { fprintf(stderr,"quad: joint evaluation requires a declared relation\n"); return 1; }
    if (opt->trace) return trace(ir,opt);
    uint64_t from = r->prior, to = qp_universe(r);
    QpEvidence evidence = {0};
    if (!states(r,opt->from,&from) || !states(r,opt->to,&to) ||
        (opt->input && !packet(r,opt->input,&evidence))) {
        fprintf(stderr,"quad: invalid evidence or state for this relation\n");
        return 2;
    }
    QpProjection p;
    unsigned fields = (1u<<r->outputs)-1;
    if (qp_project(r,from,evidence,to,fields,&p) != QW_OK) return 1;
    printf("rows=%u before=%" PRIx64 " commands=%" PRIx64 " after=%" PRIx64 " answers=%" PRIx64 "\n",
           p.count,p.before,p.commands,p.after,p.answers);
    tuples(ir,p.answers,fields);
    return 0;
}

typedef struct {
    const QIr *ir;
    QpMonitor *m, *control;
    QpCheckpoint *saved, *reference;
    const QpFrame *expected;
    QpReplica *replica;
    unsigned fields;
    uint64_t revision, steps, work, changes;
    unsigned partitions;
    int64_t time;
    const PlanArgs *opt;
} Run;

static const char *space = " \t\r\n";

static bool parse_time(const char *s, int64_t *out)
{
    if (!s || *s<'0' || *s>'9') return false;
    errno=0;
    char *end;
    intmax_t t=strtoimax(s,&end,10);
    if (*end || errno || t>INT64_MAX) return false;
    *out=t;
    return true;
}

static QwStatus select_lanes(Run *run, const QpFrame **out, bool fields)
{
    const QiRelation *r=run->ir->relation;
    char *arg=strtok(NULL,space);
    if (!arg) return QW_ETYPE;
    QpSelection v={.fields=run->fields};
    uint32_t *list=NULL, cap=0;
    if (fields) {
        v.fields=0;
        if (!strcmp(arg,"*")) { v.fields=(1u<<r->outputs)-1; arg=strtok(NULL,space); }
        while (arg) {
            unsigned i=0;
            while (i<r->outputs && strcmp(run->ir->observations[r->field[i]].name,arg)) i++;
            if (i==r->outputs || (v.fields & (1u<<i))) return QW_ETYPE;
            v.fields |= 1u<<i;
            arg=strtok(NULL,space);
        }
        const QpRow *rows=qp_view(run->m,&v.count);
        if (v.count == r->lanes) { v.all=true; v.count=0; }
        if (v.count) {
            list=malloc(v.count*sizeof *list);
            if (!list) return QW_ENOMEM;
            for (unsigned j=0; j<v.count; j++) list[j]=rows[j].lane;
        }
    } else if (!strcmp(arg,"all") || !strcmp(arg,"none")) {
        v.all=!strcmp(arg,"all");
        if (strtok(NULL,space)) return QW_ETYPE;
    } else {
        do {
            uint32_t lane;
            if (v.count==r->lanes || !number(arg,strlen(arg),r->lanes-1,&lane)) { free(list); return QW_ETYPE; }
            if (v.count==cap) {
                cap=cap ? cap*2 : 16;
                void *next=realloc(list,cap*sizeof *list);
                if (!next) { free(list); return QW_ENOMEM; }
                list=next;
            }
            list[v.count++]=lane;
        } while ((arg=strtok(NULL,space)));
    }
    v.lanes=list;
    QwStatus st=qp_select(run->m,&v,out);
    if (run->control && qp_select(run->control,&v,&run->expected)!=st) st=QW_ESNAPSHOT;
    free(list);
    return st;
}

static QwStatus take_step(Run *run, const QpFrame **out)
{
    const QiRelation *r=run->ir->relation;
    char *arg=strtok(NULL,space);
    if (!arg || run->time==INT64_MAX) return QW_ETIME;
    QpInput input={.time=run->time+1};
    if (*arg=='@') {
        if (!parse_time(arg+1,&input.time) || !(arg=strtok(NULL,space))) return QW_ETYPE;
    }
    if (!packet(r,arg,&input.base)) return QW_ETYPE;
    QpOverride *overrides=NULL;
    uint32_t cap=0;
    while ((arg=strtok(NULL,space))) {
        char *sep=strchr(arg,'=');
        QpOverride patch;
        if (!sep || input.count==r->lanes || !number(arg,(size_t)(sep-arg),r->lanes-1,&patch.lane) ||
            !packet(r,sep+1,&patch.data)) { free(overrides); return QW_ETYPE; }
        if (!overrides || input.count==cap) {
            cap=cap ? cap*2 : 16;
            void *next=realloc(overrides,cap*sizeof *overrides);
            if (!next) { free(overrides); return QW_ENOMEM; }
            overrides=next;
        }
        overrides[input.count++]=patch;
    }
    input.overrides=overrides;
    QwStatus st=qp_advance(run->m,&input,out);
    if (run->control && qp_advance(run->control,&input,&run->expected)!=st) st=QW_ESNAPSHOT;
    free(overrides);
    return st;
}

static QwStatus correct(Run *run, const QpFrame **out)
{
    char *when=strtok(NULL,space), *subject=strtok(NULL,space), *v=strtok(NULL,space);
    int64_t step;
    uint32_t lane;
    QpBits reading;
    const QiRelation *r=run->ir->relation;
    if (!v || strtok(NULL,space) || !parse_time(when,&step) || !number(subject,strlen(subject),r->lanes-1,&lane) ||
        !bits(v,strlen(v),r->readings,&reading)) return QW_ETYPE;
    QwStatus st=qp_correct(run->m,(uint64_t)step,lane,reading,out);
    if (run->control && qp_correct(run->control,(uint64_t)step,lane,reading,&run->expected)!=st)
        return QW_ESNAPSHOT;
    return st;
}

static bool verify_view(const Run *run, const QpFrame *f)
{
    const QpFrame *ref=run->expected;
    if (!ref || ref->lineage!=f->lineage || ref->restart!=f->restart || ref->count!=f->count || ref->revision!=f->revision || ref->time!=f->time || ref->step!=f->step || ref->relations.step!=f->relations.step ||
        ref->fields!=f->fields || ref->corrections!=f->corrections || qp_apply(run->replica,f)) return false;
    for (uint32_t i=0; i<f->count; i++) {
        QpDelta x=ref->changes[i],y=f->changes[i];
        if (x.lane!=y.lane || x.add!=y.add || x.remove!=y.remove) return false;
    }
    if (ref->relations.count!=f->relations.count) return false;
    for (uint32_t i=0; i<f->relations.count; i++) {
        QrelChange x=f->relations.changes[i],y=ref->relations.changes[i];
        if (x.table!=y.table || x.key!=y.key || x.delta!=y.delta) return false;
    }
    for (uint32_t i=0; i<f->corrections; i++) {
        QpRevision x=ref->revised[i],y=f->revised[i];
        if (x.step!=y.step || x.time!=y.time || x.delta.lane!=y.delta.lane ||
            x.delta.remove!=y.delta.remove || x.delta.add!=y.delta.add) return false;
    }
    uint32_t n=0, j=0;
    const QpRow *rows=qp_view(run->control,&n);
    for (uint32_t i=0; i<run->ir->relation->lanes; i++) {
        uint64_t expected=0;
        if (j<n && rows[j].lane==i) expected=rows[j++].tuples;
        if (expected!=qp_tuples(run->replica,i)) return false;
    }
    for (uint32_t i=0; i<run->ir->relation->lanes; i++) {
        uint64_t x,y;
        QwStatus st=qp_state(run->m,i,&y);
        if (st==QW_EINAPPLICABLE && !qp_active(run->m)) continue;
        if (st || qp_state(run->control,i,&x) || x!=y) return false;
    }
    return j==n;
}

static void output_frame(const QpFrame *f)
{
    printf("@%" PRIu64 " previous=%" PRIu64 " step=%" PRIu64 " tick=%" PRId64
           " fields=%x changed=%u work=%" PRIu64 " restored=%" PRIu64 " policy=%s reason=%s lineage=%" PRIu64 "\n",
           f->revision,f->previous,f->step,f->time,f->fields,f->count,f->work,f->restored,qp_policy_name(f->policy),f->reason,f->lineage);
    if (f->representation)
        printf("model=%s from=%s map_work=%" PRIu64 " peak_switch=%zu\n",
               f->representation,f->from,f->map_work,f->switch_bytes);
    if (f->policy==QP_COMPOSED)
        printf("groups live=%u incremental=%u deferred=%u promoted=%" PRIu64 "\n",
               f->groups[0],f->groups[1],f->groups[2],f->promoted);
    for (uint32_t j=0; j<f->corrections; j++) {
        const QpRevision *r=&f->revised[j];
        printf("revise step=%" PRIu64 " tick=%" PRId64 " lane=%u remove=%" PRIx64 " add=%" PRIx64 "\n",
               r->step,r->time,r->delta.lane,r->delta.remove,r->delta.add);
    }
    for (unsigned j=0; j<f->count; j++) {
        const QpDelta *d=&f->changes[j];
        if (d->remove) printf("- lane=%u fields=%x tuples=%" PRIx64 "\n",d->lane,f->old_fields,d->remove);
        if (d->add) printf("+ lane=%u fields=%x tuples=%" PRIx64 "\n",d->lane,f->fields,d->add);
    }
}

static int trace(const QIr *ir, const PlanArgs *opt)
{
    bool owned=strcmp(opt->trace,"-")!=0;
    FILE *in=owned ? fopen(opt->trace,"rb") : stdin;
    if (!in) { perror(opt->trace); return 2; }
    Run run={.ir=ir,.opt=opt,.fields=(1u<<ir->relation->outputs)-1};
    QpOptions options={.policy=QP_INCREMENTAL,.workers=opt->workers,.seed=opt->seed,.world_options=opt->options,.promotion_limit=opt->promotion_limit};
    if (opt->policy) {
        unsigned mode=0;
        while (mode<=QP_FIDELITY && strcmp(opt->policy,qp_policy_name(mode))) mode++;
        options.policy=(QpPolicy)mode;
    }
    QwStatus open_status=qp_open_with(ir,1,&options,&run.m);
    if (opt->verify) {
        run.control=qp_open(ir,1);
        run.replica=qp_replica(ir->relation,1);
    }
    size_t capacity=0, lineno=0;
    char *line=NULL;
    int rc=0;
    if (!run.m || (opt->verify && (!run.replica || !run.control))) {
        if (open_status==QW_EINAPPLICABLE && options.policy==QP_DEFERRED)
            fprintf(stderr,"quad: replay needs a sufficient certificate, history and reserve. Use quad explain or --policy continuous.\n");
        else if (open_status==QW_EINAPPLICABLE && options.policy==QP_FIDELITY)
            fprintf(stderr,"quad: fidelity needs a certified representation and complete physical inputs. Use quad explain.\n");
        else fprintf(stderr,"quad: cannot open observation plan: %s\n",qw_status_str(open_status ? open_status : QW_ENOMEM));
        rc=1;
    }
    ssize_t len;
    while (!rc && (len=getline(&line,&capacity,in))>=0) {
        lineno++;
        if (memchr(line,0,len)) { rc=2; break; }
        line[strcspn(line,"#")]=0;
        char *op=strtok(line,space);
        if (!op) continue;
        bool attempt=!strcmp(op,"try");
        if (attempt && !(op=strtok(NULL,space))) { rc=2; break; }
        QwStatus st=QW_ETYPE;
        const QpFrame *f=NULL;
        if (!strcmp(op,"switch")) {
            char *name=strtok(NULL,space);
            if (!name || strtok(NULL,space)) { rc=2; break; }
            st=qp_switch(run.m,name,&f);
            if (!st && run.control) {
                uint32_t count=0;
                const QpRow *rows=qp_view(run.control,&count);
                uint32_t *lanes=count ? malloc(count*sizeof *lanes) : NULL;
                if (count && !lanes) { rc=1; break; }
                for (uint32_t i=0; i<count; i++) lanes[i]=rows[i].lane;
                QpSelection same={.fields=run.fields,.count=count,.lanes=lanes};
                st=qp_select(run.control,&same,&run.expected);
                free(lanes);
            }
        } else if (!strcmp(op,"mark") && !strtok(NULL,space)) {
            qp_forget(run.saved);
            qp_forget(run.reference);
            run.saved=run.reference=NULL;
            st=qp_checkpoint(run.m,&run.saved);
            if (!st && run.control) st=qp_checkpoint(run.control,&run.reference);
            if (!st) {
                if (!opt->quiet) printf("checkpoint revision=%" PRIu64 " bytes=%zu\n",
                                        run.revision,qp_checkpoint_bytes(run.saved));
                continue;
            }
        } else if (!strcmp(op,"restore") && !strtok(NULL,space)) {
            st=qp_restore(&run.m,run.saved,&f);
            if (run.control && qp_restore(&run.control,run.reference,&run.expected)!=st) st=QW_ESNAPSHOT;
        } else if (!strcmp(op,"watch") || !strcmp(op,"fields")) st=select_lanes(&run,&f,*op=='f');
        else if (!strcmp(op,"step")) st=take_step(&run,&f);
        else if (!strcmp(op,"correct")) st=correct(&run,&f);
        if (st) {
            if (attempt && (st==QW_ECONTRADICTION || (!strcmp(op,"switch") && st==QW_EINAPPLICABLE))) {
                if (!opt->quiet) printf("refused line=%zu revision=%" PRIu64 "\n",lineno,run.revision);
                continue;
            }
            if (st==QW_EINAPPLICABLE && !strcmp(op,"switch"))
                fprintf(stderr,"quad: trace line %zu: check the requested fields, map, guard and replay reserve with quad explain\n",lineno);
            else fprintf(stderr,"quad: trace line %zu: %s\n",lineno,qw_status_str(st));
            rc=1;
            break;
        }
        if (run.replica && !verify_view(&run,f)) {
            fprintf(stderr,"quad: delivery mismatch on line %zu\n",lineno);
            rc=1;
            break;
        }
        if (!opt->quiet) { output_frame(f); print_relations(ir->relations,&f->relations); }
        if (run.partitions<f->partitions) run.partitions=f->partitions;
        run.fields=f->fields;
        run.revision=f->revision;
        run.steps=f->step;
        run.time=f->time;
        run.work+=f->work;
        run.changes+=f->count;
    }
    if (ferror(in)) rc=2;
    if (!rc && opt->workers) {
        unsigned n=qp_workers(run.m);
        const char *reason=qp_serial_reason(ir);
        printf("workers=%u partitions=%u mode=%s\n",n,run.partitions,n>1 ? "replicas" :
               reason ? reason : opt->workers>1 ? "worker creation unavailable" : "serial request");
    }
    if (!rc) printf("revisions=%" PRIu64 " steps=%" PRIu64 " changes=%" PRIu64
                    " work=%" PRIu64 " history_bytes=%zu verified=%s\n",
                    run.revision,run.steps,run.changes,run.work,qp_history_bytes(qp_history(run.m)),
                    opt->verify?"yes":"no");
    free(line);
    if (owned) fclose(in);
    qp_forget(run.saved);
    qp_forget(run.reference);
    qp_release(run.replica);
    qp_close(run.control);
    qp_close(run.m);
    return rc;
}

void print_relations(const QiRelations *s, const QrelFrame *f)
{
    for (uint32_t i=0; i<f->count; i++) {
        const QrelChange *d=&f->changes[i];
        printf("relation=%s source=%s target=%s delta=%+" PRId64 "\n",
               qrel_table(s,d->table),s->names[d->key/s->size],s->names[d->key%s->size],d->delta);
    }
}
