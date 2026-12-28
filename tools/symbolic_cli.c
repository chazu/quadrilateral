#include "plan_cli.h"
#include "observe/symbolic.h"
#include <inttypes.h>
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

int symbolic_trace(const QIr *ir, const PlanArgs *args)
{
    QxBelief belief;
    QxDual check={0};
    if (args->promotion_limit || (args->policy && strcmp(args->policy,"auto") && strcmp(args->policy,"continuous")) ||
        qx_begin(ir->affine,&belief)) {
        fprintf(stderr,"quad: unsupported affine policy\n");
        return 2;
    }
    FILE *input=!strcmp(args->trace,"-") ? stdin : fopen(args->trace,"r");
    if (!input) { perror(args->trace); return 1; }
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
        if (!affine_request(ir->affine,&belief,args->verify ? &check : NULL,args->quiet,n,words)) {
            rc=1;
            break;
        }
    }
    if (ferror(input)) rc=1;
    if (input!=stdin) fclose(input);
    free(line);
    if (rc) fprintf(stderr,"quad: %s:%u: refused symbolic request\n",args->trace,number);
    else printf("revisions=%" PRIu64 " work=%" PRIu64 " retained=%zu verified=%s\n",
                belief.revision,belief.work,sizeof belief,args->verify ? "yes" : "no");
    return rc;
}
