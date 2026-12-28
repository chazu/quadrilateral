#include "plan_cli.h"
#include "quad/word.h"
#include "observe/symbolic.h"
#include <inttypes.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned token(char c) { return c=='?' ? QX_UNKNOWN : c=='0' ? 0 : c=='1' ? 1 : 3; }

static bool affine_request(const QiAffine *a, QxBelief *b, QxDual *check, bool quiet, unsigned n, char **args)
{
    bool step=!strcmp(args[0],"step");
    if (n!=2 || (!step && strcmp(args[0],"read"))) return false;
    const char *s=args[1];
    if (step ? strlen(s)!=3 || s[1]!=':' : strlen(s)!=1) return false;
    unsigned command=step ? token(s[0]) : QX_UNKNOWN, reading=token(s[step ? 2 : 0]);
    if (command>QX_UNKNOWN || reading>QX_UNKNOWN) return false;
    QwStatus st=qx_update(a,b,step,command,reading);
    if (check && !qx_verify(check,a,step,command,reading,b,st)) {
        fprintf(stderr,"quad: elimination disagrees with the affine observer\n");
        return false;
    }
    if (st) { fprintf(stderr,"quad: inconsistent affine evidence\n"); return false; }
    if (!quiet) {
        unsigned value=qx_target(a,b);
        printf("@%" PRIu64 " tick=%" PRIu64 " free=%u target=%s",b->revision,b->step,b->diff.n,
               value==QX_UNKNOWN ? "unknown" : value ? "1" : "0");
        if (!b->diff.n) printf(" state=%" PRIu64,b->point);
        putchar('\n');
    }
    return true;
}

static bool number32(const char *s, uint32_t *x)
{
    uint32_t result=0;
    if (!s || !*s) return false;
    for (; *s; s++) {
        unsigned c=*s-'0';
        if (c>9 || result>(UINT32_MAX-c)/10) return false;
        result=result*10+c;
    }
    *x=result;
    return true;
}

typedef struct {
    uint64_t revision, step, work, scans, restore;
    size_t peak, scratch;
} WordCost;

static bool signed64(const char *s, int64_t *out)
{
    char *end=NULL;
    errno=0;
    intmax_t n=strtoimax(s,&end,10);
    if (!*s || *end || errno || n<=INT64_MIN || n>=INT64_MAX) return false;
    *out=(int64_t)n;
    return true;
}

static bool mixed_input(const QIr *ir, QxRequest *q, QxPacket *packet, QxInput *input, unsigned n, char **args)
{
    if (!strcmp(args[0],"set") && n==5) {
        input->path=args[1];
        input->kind=args[2];
        if (!signed64(args[3],&input->value.lo) || !signed64(args[4],&input->value.hi)) return false;
        q->inputs=input;
        q->count=1;
    } else if (!strcmp(args[0],"switch") && n==3) {
        q->owner=args[1];
        q->model=args[2];
    } else if (!strcmp(args[0],"read") && n==2 && ir->affine && strlen(args[1])==1) {
        *packet=(QxPacket){QX_UNKNOWN,token(args[1][0])};
        q->affine=packet;
    } else if (strcmp(args[0],"sample") || n!=1) return false;
    return true;
}

static bool session_request(QxSession *s, const QIr *ir, WordCost *cost, bool quiet, unsigned n, char **args)
{
    QxRequest q={0};
    QxPacket packet;
    QxInput input;
    const QiWord *l=ir->word;
    if (!strcmp(args[0],"step")) {
        unsigned j=1;
        if (ir->affine) {
            if (n<=j || strlen(args[j])!=3 || args[j][1]!=':') return false;
            packet=(QxPacket){token(args[j][0]),token(args[j][2])};
            q.affine=&packet;
            j++;
        }
        if (l) {
            if (n<j+2 || !number32(args[j],&q.drive.a) || !number32(args[j+1],&q.drive.b)) return false;
            j+=2;
        }
        if (n!=j) return false;
        q.advance=true;
    } else if (!strcmp(args[0],"watch") && n==2 && l) {
        if (!strcmp(args[1],"total")) q.watch=QX_TOTAL;
        else if (!strcmp(args[1],"none")) q.watch=QX_NONE;
        else if (!strcmp(args[1],"all")) q.watch=QX_ALL;
        else if (number32(args[1],&q.site)) q.watch=QX_POINT;
        else return false;
    } else if (!ir->bridge || !mixed_input(ir,&q,&packet,&input,n,args)) return false;
    const QxFrame *f;
    QwStatus st=qx_request(s,&q,&f);
    if (st) { fprintf(stderr,"quad: boundary refused: %s\n",qw_status_str(st)); return false; }
    cost->revision=f->revision;
    cost->step=f->step;
    cost->work+=f->work;
    cost->scans+=f->scans;
    if (cost->restore<f->restored) cost->restore=f->restored;
    if (cost->peak<f->retained) cost->peak=f->retained;
    if (cost->scratch<f->transient) cost->scratch=f->transient;
    if (!quiet) {
        printf("@%" PRIu64 " tick=%" PRIu64 " policy=%s",f->revision,f->step,qp_policy_name(f->policy));
        if (f->watch==QX_POINT) printf(" site=%u value=%u",f->site,f->value);
        else if (f->watch==QX_TOTAL) printf(" total=%u",f->value);
        else if (f->watch==QX_ALL && l) for (unsigned i=0; i<l->sites; i++) printf(" %u",f->all[i]);
        if (ir->bridge) {
            if (ir->affine) printf(" free=%u target=%s",f->belief->diff.n,
                f->target==QX_UNKNOWN ? "unknown" : f->target ? "1" : "0");
            if (ir->relation) printf(" commands=%x tuples=%" PRIx64 " -%" PRIx64 " +%" PRIx64,
                f->sample.commands,f->tuples,f->removed,f->added);
            for (unsigned i=0; i<ir->nobservations; i++) {
                char value[256];
                qo_format(f->values[i],value,sizeof value);
                printf(" %s=%s",ir->observations[i].name,value);
            }
        }
        putchar('\n');
    }
    return true;
}

int symbolic_trace(const QIr *ir, const PlanArgs *args)
{
    QxSession *session=NULL;
    WordCost cost={0};
    QxBelief belief={0};
    QxDual check={0};
    if (ir->word || ir->bridge) {
        QpOptions opt={.seed=args->seed,.world_options=args->options,.promotion_limit=args->promotion_limit};
        if (args->policy) {
            unsigned i=0;
            while (i<=QP_AUTO && strcmp(qp_policy_name(i),args->policy)) i++;
            if (i>QP_AUTO) { fprintf(stderr,"quad: unsupported word policy\n"); return 2; }
            opt.policy=i;
        }
        QwStatus st=qx_open(ir,&opt,args->verify,&session);
        if (st) { fprintf(stderr,"quad: session refused: %s\n",qw_status_str(st)); return 1; }
    } else if (args->promotion_limit || (args->policy && strcmp(args->policy,"auto") && strcmp(args->policy,"continuous")) ||
        qx_begin(ir->affine,&belief)) {
        fprintf(stderr,"quad: unsupported affine policy\n");
        return 2;
    }
    bool owned=strcmp(args->trace,"-")!=0;
    FILE *input=owned ? fopen(args->trace,"r") : stdin;
    if (!input) { perror(args->trace); qx_close(session); return 1; }
    char *line=NULL;
    size_t capacity=0;
    ssize_t length;
    int rc=0;
    unsigned number=0;
    while ((length=getline(&line,&capacity,input))>=0) {
        number++;
        if (memchr(line,0,(size_t)length)) { rc=2; break; }
        char *words[8];
        unsigned n=0;
        for (char *w=strtok(line," \t\r\n"); w && *w!='#'; w=strtok(NULL," \t\r\n")) {
            if (n==8) { rc=2; break; }
            words[n++]=w;
        }
        if (rc) break;
        if (!n) continue;
        bool ok=session ? session_request(session,ir,&cost,args->quiet,n,words) :
            affine_request(ir->affine,&belief,args->verify ? &check : NULL,args->quiet,n,words);
        if (!ok) {
            rc=1;
            break;
        }
    }
    if (ferror(input)) rc=1;
    if (owned) fclose(input);
    free(line);
    if (rc) fprintf(stderr,"quad: %s:%u: refused symbolic request\n",args->trace,number);
    else if (session) printf("revisions=%" PRIu64 " tick=%" PRIu64 " work=%" PRIu64
        " scans=%" PRIu64 " max_restore=%" PRIu64 " retained=%zu transient=%zu verified=%s\n",
        cost.revision,cost.step,cost.work,cost.scans,cost.restore,cost.peak,cost.scratch,args->verify ? "yes" : "no");
    else printf("revisions=%" PRIu64 " work=%" PRIu64 " retained=%zu verified=%s\n",
                belief.revision,belief.work,sizeof belief,args->verify ? "yes" : "no");
    qx_close(session);
    return rc;
}
