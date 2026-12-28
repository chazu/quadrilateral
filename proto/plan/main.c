#include "reference.h"
#include <inttypes.h>

static int usage(FILE *out)
{
    fprintf(out,"usage: quad-plan explain PROGRAM.quad\n"
                "       quad-plan run PROGRAM.quad [TRACE|-] [--verify] [--quiet]\n"
                "                     [--policy auto|continuous|incremental|deferred]\n"
                "Trace: watch all | watch none | watch LANE ...\n"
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

static void tuples(const Model *m,unsigned lane,char sign,uint64_t mask)
{
    while (mask) {
        unsigned value=take_bit(&mask);
        printf("%c lane=%u",sign,lane);
        for (unsigned j=0;j<m->outputs;j++) printf(" %s=%u",m->observe[j].name,value>>j&1);
        putchar('\n');
    }
}

static void print_frame(const Model *m,const Frame *f,size_t bytes)
{
    printf("@%" PRIu64 " tick=%" PRIu64 " policy=%s reason=%s transitions=%" PRIu64
           " reconstructed=%" PRIu64 " checks=%" PRIu64 " guard_work=%" PRIu64
           " bytes=%zu changed=%u\n",f->revision,f->tick,
           policy_name[f->policy],f->reason,f->transitions,f->restored,
           f->validations,f->guard_work,bytes,f->count);
    for (unsigned i=0;i<f->count;i++) {
        const Delta *d=&f->changes[i];
        tuples(m,d->lane,'-',d->remove);
        tuples(m,d->lane,'+',d->add);
    }
}

static bool run(const Model *m,const Proof *p,FILE *file,Policy mode,bool verify,bool quiet)
{
    Engine *e=start_engine(m,p,mode);
    if (!e) { fprintf(stderr,"deferred refused: %s\n",p->blocked); return false; }
    Reference *oracle=verify ? start_reference(m):NULL;
    if (verify && !oracle) { stop_engine(e); return false; }
    size_t cap=0,peak=retained(e);
    char *line=NULL;
    ssize_t n;
    unsigned lineno=0;
    bool ok=true;
    uint64_t steps[POLICIES]={0}, changes=0, transitions=0, revisions=0, validation=0;
    while ((n=getline(&line,&cap,file))>=0) {
        lineno++;
        if (memchr(line,0,(size_t)n)) { fprintf(stderr,"line %u: unexpected NUL\n",lineno); ok=false; break; }
        line[strcspn(line,"#")]=0;
        char *op=strtok(line," \t\r\n");
        if (!op) continue;
        Request in={0};
        Frame frame;
        char why[128]="invalid command, reading or lane";
        ok=parse(op,m,&in) && execute(e,&in,&frame,why,sizeof why);
        if (!ok) fprintf(stderr,"line %u refused: %s\n",lineno,why);
        else {
            if (oracle) compare_reference(oracle,&in,e,&frame);
            if (!quiet) print_frame(m,&frame,retained(e));
            if (in.step) steps[frame.policy]++;
            transitions+=frame.transitions;
            validation+=frame.validations+frame.guard_work;
            changes+=frame.count;
            revisions++;
            if (retained(e)>peak) peak=retained(e);
        }
        free(in.patch);
        if (!ok) break;
    }
    if (ferror(file)) { perror("trace"); ok=false; }
    if (ok) printf("revisions=%" PRIu64 " continuous=%" PRIu64 " incremental=%" PRIu64
                   " deferred=%" PRIu64 " transitions=%" PRIu64 " changed_lanes=%" PRIu64
                   " validation_work=%" PRIu64 " peak_bytes=%zu verified=%s\n",revisions,steps[CONTINUOUS],
                   steps[INCREMENTAL],steps[DEFERRED],transitions,changes,validation,peak,oracle ? "yes":"no");
    free(line);
    stop_engine(e);
    stop_reference(oracle);
    return ok;
}

int main(int argc,char **argv)
{
    if (argc==2 && !strcmp(argv[1],"--help")) return usage(stdout);
    if (argc<3) return usage(stderr);
    bool show=!strcmp(argv[1],"explain"),verify=false,quiet=false;
    if (show ? argc!=3:strcmp(argv[1],"run")!=0) return usage(stderr);
    const char *trace=NULL;
    Policy mode=AUTO;
    for (int i=3;i<argc;i++) {
        if (!strcmp(argv[i],"--verify")) verify=true;
        else if (!strcmp(argv[i],"--quiet")) quiet=true;
        else if (!strcmp(argv[i],"--policy") && i+1<argc) {
            i++;
            mode=0;
            while (mode<POLICIES && strcmp(argv[i],policy_name[mode])) mode++;
            if (mode==POLICIES) return usage(stderr);
        } else if (!trace && (argv[i][0]!='-' || !strcmp(argv[i],"-"))) trace=argv[i];
        else return usage(stderr);
    }
    Model m;
    Proof p;
    if (!compile_model(&m,argv[2])) return 1;
    bool ok=analyze(&m,&p);
    if (ok && show) explain(&m,&p,stdout);
    else if (ok) {
        FILE *file=trace && strcmp(trace,"-") ? fopen(trace,"rb"):stdin;
        if (!file) { perror(trace); ok=false; }
        else {
            ok=run(&m,&p,file,mode,verify,quiet);
            if (file!=stdin) fclose(file);
        }
    }
    free_model(&m);
    return !ok;
}
