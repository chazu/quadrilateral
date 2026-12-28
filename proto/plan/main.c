#include "reference.h"
#include "profile.h"
#include "bench.h"
#include "compose.h"
#include "fidelity.h"
#include "authority.h"
#include "parallel.h"
#include "scale.h"
#include <inttypes.h>

static int usage(FILE *out)
{
    fprintf(out,"usage: quad-plan explain PROGRAM.quad\n       quad-plan witness PROGRAM.quad\n"
                "       quad-plan run PROGRAM.quad [TRACE|-] [--verify] [--quiet|--decisions]\n"
                "                     [--policy auto|continuous|incremental|deferred|composed] [--workers N]\n"
                "       quad-plan commit PROGRAM.quad [TRACE|-] [--verify] [--quiet]\n"
                "       quad-plan bench PROGRAM.quad [TRACE|-]\n"
                "       quad-plan scale PROGRAM.quad [TRACE|-] [--workers N] [--budget-us N] [--budget-bytes N]\n"
                "Trace: watch all | watch none | watch LANE ...\n"
                "       fields NAME ... | fields *\n"
                "       step INPUT [LANE=INPUT ...]\n"
                "INPUT is a decimal command, followed by :0 or :1 when a reading is declared.\n"
                "Use zero-based, increasing lane numbers. A watch takes effect at the current time.\n");
    return out==stdout ? 0:2;
}

static bool decimal(const char *s,unsigned limit,unsigned *value)
{
    if (!*s) return false;
    unsigned n=0;
    for (;*s;s++) {
        if (*s<'0' || *s>'9') return false;
        n=10*n+(*s-'0');
        if (n>=limit) return false;
    }
    *value=n;
    return true;
}

static bool symbol(char *text,const Model *m,unsigned *out)
{
    char *colon=strchr(text,':');
    unsigned u, reading=0;
    if (!!colon!=!!m->readings) return false;
    if (colon) {
        *colon=0;
        if (!decimal(colon+1,2,&reading)) return false;
    }
    if (!decimal(text,1u<<m->controls,&u)) return false;
    *out=u|(reading<<m->controls);
    return true;
}

static bool parse(char *op,const Model *m,Request *in)
{
    const char *spaces=" \t\r\n";
    char *arg=strtok(NULL,spaces);
    if (!arg) return false;
    if (!strcmp(op,"fields")) {
        if (!strcmp(arg,"*")) {
            in->fields=(1u<<m->outputs)-1;
            return !strtok(NULL,spaces);
        }
        for (;arg;arg=strtok(NULL,spaces)) {
            unsigned i=0;
            while (i<m->outputs && strcmp(arg,m->observe[i].name)) i++;
            if (i==m->outputs || (in->fields&(1u<<i))) return false;
            in->fields|=1u<<i;
        }
        return true;
    }
    if (!strcmp(op,"step")) {
        in->step=true;
        if (!symbol(arg,m,&in->base)) return false;
        arg=strtok(NULL,spaces);
    } else if (!strcmp(op,"watch")) {
        if (!strcmp(arg,"all") || !strcmp(arg,"none")) {
            in->all=!strcmp(arg,"all");
            return !strtok(NULL,spaces);
        }
    } else return false;
    unsigned cap=0;
    for (;arg;arg=strtok(NULL,spaces)) {
        Patch p={0};
        if (in->step) {
            char *eq=strchr(arg,'=');
            if (!eq) return false;
            *eq=0;
            if (!symbol(eq+1,m,&p.symbol)) return false;
        }
        if (!decimal(arg,m->lanes,&p.lane) || in->count==m->lanes) return false;
        if (in->count==cap) {
            cap=cap ? cap*2:8;
            in->patch=realloc(in->patch,cap*sizeof *in->patch);
            CHECK(in->patch);
        }
        in->patch[in->count++]=p;
    }
    return true;
}

static void tuples(const Model *m,unsigned fields,unsigned lane,char sign,uint64_t mask)
{
    while (mask) {
        unsigned value=take_bit(&mask);
        printf("%c lane=%u",sign,lane);
        for (unsigned j=0;j<m->outputs;j++) if (fields&(1u<<j))
            printf(" %s=%u",m->observe[j].name,value>>j&1);
        putchar('\n');
    }
}

static void print_frame(const Model *m,const Frame *f,size_t bytes,bool decisions)
{
    printf("@%" PRIu64 " tick=%" PRIu64 " policy=%s reason=%s transitions=%" PRIu64
           " reconstructed=%" PRIu64 " checks=%" PRIu64 " guard_work=%" PRIu64
           " bytes=%zu watching=%u history=%u packed=%u changed=%u\n",f->revision,f->tick,
           policy_name[f->policy],f->reason,f->transitions,f->restored,
           f->validations,f->guard_work,bytes,f->demand,f->history,f->packed,f->count);
    if (f->representation)
        printf("  representation=%s from=%s map_work=%" PRIu64 " switch_bytes=%zu\n",
               f->representation,f->previous_model,f->map_work,f->switch_bytes);
    if (f->policy==COMPOSED)
        printf("  groups continuous=%u incremental=%u deferred=%u\n",
               f->parts[CONTINUOUS],f->parts[INCREMENTAL],f->parts[DEFERRED]);
    if (!decisions) for (unsigned i=0;i<f->nrelations;i++) {
        RuleChange d=f->relations[i];
        printf("rule=%s %c->%c delta=%+" PRId64 "\n",d.name,'a'+d.arc/3,'a'+d.arc%3,d.change);
    }
    if (decisions) return;
    for (unsigned i=0;i<f->count;i++) {
        const Delta *d=&f->changes[i];
        tuples(m,f->previous_fields,d->lane,'-',d->remove);
        tuples(m,f->fields,d->lane,'+',d->add);
    }
}

/* Parse both streaming runs and benchmark traces through one grammar.
 * Only benchmarking retains an entire input trace. */
static int read_action(FILE *file,const Model *m,char **line,size_t *capacity,Action *a)
{
    ssize_t n;
    a->request=(Request){0};
    while ((n=getline(line,capacity,file))>=0) {
        a->line++;
        if (memchr(*line,0,(size_t)n)) { fprintf(stderr,"line %u: unexpected NUL\n",a->line); return -1; }
        (*line)[strcspn(*line,"#")]=0;
        char *op=strtok(*line," \t\r\n");
        if (!op) continue;
        if (parse(op,m,&a->request)) return 1;
        fprintf(stderr,"line %u refused: invalid command, field, reading or lane\n",a->line);
        free(a->request.patch);
        return -1;
    }
    if (ferror(file)) { perror("trace"); return -1; }
    return 0;
}

static bool compare(const Model *m,const Proof *p,FILE *file,Scale *config)
{
    uint64_t begin=monotonic_ns();
    Action *trace=NULL, action={0};
    size_t count=0, room=0, cap=0;
    char *line=NULL;
    int status;
    while ((status=read_action(file,m,&line,&cap,&action))>0) {
        if (count==room) {
            room=room ? 2*room:128;
            trace=realloc(trace,room*sizeof *trace);
            CHECK(trace);
        }
        trace[count++]=action;
    }
    if (config) config->parse_ns=monotonic_ns()-begin;
    bool ok=status==0 && (config ? scale(m,p,trace,count,config):benchmark(m,p,trace,count));
    for (size_t i=0;i<count;i++) free(trace[i].request.patch);
    free(trace);
    free(line);
    return ok;
}

static bool run(const Model *m,const Proof *p,FILE *file,Policy mode,bool verify,bool quiet,bool decisions,unsigned workers)
{
    if (mode==DEFERRED && p->blocked) { fprintf(stderr,"deferred refused: %s\n",p->blocked); return false; }
    Team *team=workers>1 ? team_new(m,p,mode,workers):NULL;
    if (workers>1 && !team) { fprintf(stderr,"cannot partition population across %u workers\n",workers); return false; }
    Engine *e=!team || verify ? start_engine(m,p,team ? CONTINUOUS:mode):NULL;
    Reference *oracle=verify ? start_reference(m):NULL;
    if (verify && !oracle) { stop_engine(e); team_free(team); return false; }
    size_t cap=0,peak=team ? team_payload(team):retained(e);
    char *line=NULL;
    int status;
    Action action={0};
    uint64_t steps[POLICIES]={0}, changes=0, transitions=0, revisions=0, validation=0;
    while ((status=read_action(file,m,&line,&cap,&action))>0) {
        Frame frame;
        char why[128];
        bool accepted=team ? team_execute(team,&action.request,&frame,why,sizeof why):
                             execute(e,&action.request,&frame,why,sizeof why);
        if (!accepted) {
            fprintf(stderr,"line %u refused: %s\n",action.line,why);
            free(action.request.patch);
            status=-1;
            break;
        }
        if (oracle && team) {
            Frame serial;
            CHECK(execute(e,&action.request,&serial,why,sizeof why));
            compare_reference(oracle,&action.request,e,&serial);
            compare_team(team,&frame,e,&serial,oracle);
        } else if (oracle) compare_reference(oracle,&action.request,e,&frame);
        size_t bytes=team ? team_payload(team):retained(e);
        if (!quiet) print_frame(m,&frame,bytes,decisions);
        if (team) {
            for (unsigned i=CONTINUOUS;i<=DEFERRED;i++) steps[i]+=frame.parts[i];
        } else if (action.request.step) steps[frame.policy]++;
        transitions+=frame.transitions+frame.map_work;
        validation+=frame.validations+frame.guard_work;
        changes+=frame.count;
        revisions++;
        if (frame.switch_bytes>peak) peak=frame.switch_bytes;
        if (bytes>peak) peak=bytes;
        free(action.request.patch);
    }
    bool ok=status==0;
    if (ok && team) printf("workers=%u ",workers);
    if (ok && steps[COMPOSED]) printf("composed=%" PRIu64 " ",steps[COMPOSED]);
    if (ok) printf("revisions=%" PRIu64 " continuous=%" PRIu64 " incremental=%" PRIu64
                   " deferred=%" PRIu64 " transitions=%" PRIu64 " changed_lanes=%" PRIu64
                   " validation_work=%" PRIu64 " peak_bytes=%zu verified=%s\n",revisions,steps[CONTINUOUS],
                   steps[INCREMENTAL],steps[DEFERRED],transitions,changes,validation,peak,oracle ? "yes":"no");
    free(line);
    stop_engine(e);
    team_free(team);
    stop_reference(oracle);
    return ok;
}

int main(int argc,char **argv)
{
    if (argc==2 && !strcmp(argv[1],"--help")) return usage(stdout);
    if (argc<3) return usage(stderr);
    bool scaling=!strcmp(argv[1],"scale");
    bool show=!strcmp(argv[1],"explain"),bench=scaling || !strcmp(argv[1],"bench"),verify=false,quiet=false;
    Scale config={0};
    bool counter=!strcmp(argv[1],"witness"),decisions=false,commit=!strcmp(argv[1],"commit");
    if (show || counter) {
        if (argc!=3) return usage(stderr);
    } else if (!bench && !commit && strcmp(argv[1],"run")) return usage(stderr);
    const char *trace=NULL;
    Policy mode=AUTO;
    unsigned workers=scaling ? 4:1;
    for (int i=3;i<argc;i++) {
        if (!bench && !strcmp(argv[i],"--verify")) verify=true;
        else if (!bench && !decisions && !strcmp(argv[i],"--quiet")) quiet=true;
        else if (!bench && !commit && !quiet && !strcmp(argv[i],"--decisions")) decisions=true;
        else if ((!bench || scaling) && !commit && !strcmp(argv[i],"--workers") && i+1<argc) {
            if (!natural(argv[++i],MAX_WORKERS,&workers) || !workers) return usage(stderr);
        } else if (scaling && !strcmp(argv[i],"--budget-us") && i+1<argc) {
            if (!natural(argv[++i],UINT32_MAX,&config.budget_us)) return usage(stderr);
        } else if (scaling && !strcmp(argv[i],"--budget-bytes") && i+1<argc) {
            if (!natural(argv[++i],UINT32_MAX,&config.budget_bytes)) return usage(stderr);
        } else if (!bench && !commit && !strcmp(argv[i],"--policy") && i+1<argc) {
            i++;
            mode=0;
            while (mode<POLICIES && strcmp(argv[i],policy_name[mode])) mode++;
            if (mode==POLICIES) return usage(stderr);
        } else if (!trace && (argv[i][0]!='-' || !strcmp(argv[i],"-"))) trace=argv[i];
        else return usage(stderr);
    }
    Model m;
    Proof p;
    config.workers=workers;
    uint64_t begin=monotonic_ns();
    Front *front=open_program(argv[2]);
    if (!front) return 1;
    int special=specialized(front,argv[1],trace,policy_name[mode],verify,quiet,workers);
    if (special>=0) { qf_free(front); return special; }
    if (!compile_boolean(&m,front)) return 1;
    if (m.subject || commit) {
        Strategy s;
        bool ok=false;
        if (!m.subject) fprintf(stderr,"commit requires a declared authority\n");
        else if (!commit && !show) fprintf(stderr,"an authority program requires explain or commit\n");
        else {
            bool causal=strategy(&m,&s);
            if (show) { explain_strategy(&m,&s,stdout); ok=true; }
            else if (!causal) fprintf(stderr,"commit refused: no causal strategy from the seed\n");
            else {
                bool opened=trace && strcmp(trace,"-");
                FILE *file=opened ? fopen(trace,"rb"):stdin;
                if (!file) perror(trace);
                else ok=commit_trace(&m,&s,file,verify,quiet);
                if (file && opened) fclose(file);
            }
        }
        free_model(&m);
        return !ok;
    }
    bool ok=analyze(&m,&p);
    config.compile_ns=monotonic_ns()-begin;
    if (ok && show) { explain(&m,&p,stdout); network_explain(&m,&p,stdout); explain_fidelity(&m,stdout); }
    else if (ok && counter) witness(&m,&p,stdout);
    else if (ok) {
        bool opened=trace && strcmp(trace,"-");
        FILE *file=opened ? fopen(trace,"rb"):stdin;
        if (!file) { perror(trace); ok=false; }
        else {
            ok=bench ? compare(&m,&p,file,scaling ? &config:NULL):run(&m,&p,file,mode,verify,quiet,decisions,workers);
            if (opened) fclose(file);
        }
    }
    free_model(&m);
    return !ok;
}
