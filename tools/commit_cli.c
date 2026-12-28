#include "plan_cli.h"
#include "quad/authority.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool number(const char *s, unsigned limit, unsigned *value)
{
    if (!s || !*s) return false;
    unsigned n=0;
    for (; *s; s++) {
        if (*s<'0' || *s>'9') return false;
        n=n*10+(*s-'0');
        if (n>=limit) return false;
    }
    *value=n;
    return true;
}

static bool command(const QiRelation *r, char *s, QaCommand *out)
{
    *out=(QaCommand){.action=QA_STEP};
    if (!strcmp(s,"start")) out->action=QA_START;
    else if (!strcmp(s,"end")) out->action=QA_END;
    else {
        char *sep=strchr(s,':');
        if (sep) {
            *sep=0;
            out->check=true;
            if (!number(sep+1,1u<<r->registers,&out->expected)) return false;
        }
        if (!number(s,1u<<r->commands,&out->input)) return false;
    }
    return true;
}

static void print_record(char sign, uint32_t index, QaRecord row)
{
    if (!row.lifetime) return;
    static const char *const op[]={"start","step","end"};
    printf("%c row=%u op=%s tick=%" PRId64 " life=%" PRIu64 " state=%u answer=%u",
           sign,index,op[row.command.action],row.tick,row.lifetime,row.state,row.answer);
    if (row.command.action==QA_STEP) printf(" input=%u",row.command.input);
    if (row.command.check) printf(" expected=%u",row.command.expected);
    putchar('\n');
}

static void print_frame(const QaFrame *f)
{
    printf("@%" PRIu64 " parent=%" PRIu64 " tick=%" PRId64 " rows=%u\n",f->revision,f->previous,f->time,f->length);
    for (uint32_t i=0; i<f->count; i++) {
        print_record('-',f->changes[i].position,f->changes[i].remove);
        print_record('+',f->changes[i].position,f->changes[i].add);
    }
    const QoFrame *views=&f->observations;
    for (unsigned j=0; j<views->count; j++) {
        const QoChange *change=&views->changes[j];
        const char *name=views->ir->observations[change->field].name;
        char value[512];
        if (change->remove.kind!=QO_ABSENT) {
            qo_format(change->remove,value,sizeof value);
            printf("- observation=%s %s\n",name,value);
        }
        if (change->add.kind!=QO_ABSENT) {
            qo_format(change->add,value,sizeof value);
            printf("+ observation=%s %s\n",name,value);
        }
    }
    print_relations(views->ir->relations,&views->relations);
    if (f->live.answer!=f->prior.answer || f->live.lifetime!=f->prior.lifetime) {
        if (f->prior.lifetime) printf("- live=%" PRIu64 " answer=%u\n",f->prior.lifetime,f->prior.answer);
        if (f->live.lifetime) printf("+ live=%" PRIu64 " answer=%u\n",f->live.lifetime,f->live.answer);
    }
}

int commit_trace(const QIr *ir, const QiOptions *opt, uint64_t seed, const PlanArgs *args)
{
    QaSession *session=NULL;
    QwStatus st=qa_open(ir,seed,opt,&session);
    if (st) {
        fprintf(stderr,"quad: commitment needs a declared authority and a causal strategy: %s\n",qw_status_str(st));
        return 1;
    }
    bool owned=strcmp(args->commit,"-")!=0;
    FILE *in=owned ? fopen(args->commit,"rb") : stdin;
    if (!in) { perror(args->commit); qa_close(session); return 2; }
    int rc=0;
    size_t cap=0, lineno=0;
    char *buf=NULL;
    unsigned refused=0;
    ssize_t n;
    const char *space=" \t\r\n";
    QaCommand *cmd=calloc(ir->relation->history,sizeof *cmd);
    QaReader *reader=args->verify ? qa_reader(ir->relation) : NULL;
    if (!cmd || (args->verify && !reader)) rc=1;
    while (!rc && (n=getline(&buf,&cap,in))>=0) {
        lineno++;
        if (memchr(buf,0,n)) { rc=2; break; }
        buf[strcspn(buf,"#")]=0;
        char *op=strtok(buf,space);
        if (!op) continue;
        bool attempt=!strcmp(op,"try");
        if (attempt && !(op=strtok(NULL,space))) { rc=2; break; }
        const QaFrame *f=NULL;
        uint64_t previous=qa_revision(session);
        if (!strcmp(op,"mark") && !strtok(NULL,space) && !attempt) {
            st=qa_mark(session);
            if (!st) {
                if (!args->quiet) printf("mark revision=%" PRIu64 "\n",previous);
                continue;
            }
        } else if (!strcmp(op,"restore") && !strtok(NULL,space)) st=qa_restore(session,previous,&f);
        else if (!strcmp(op,"correct")) {
            char *index=strtok(NULL,space);
            char *replacement=strtok(NULL,space);
            unsigned position;
            if (!replacement || strtok(NULL,space) || !number(index,QP_HISTORY+1,&position) ||
                !command(ir->relation,replacement,cmd) || cmd->action!=QA_STEP) { rc=2; break; }
            st=qa_correct(session,previous,position,*cmd,&f);
        } else if (!strcmp(op,"batch")) {
            unsigned count=0;
            for (char *v=strtok(NULL,space); v; v=strtok(NULL,space)) {
                if (count>=ir->relation->history || !command(ir->relation,v,&cmd[count++])) { rc=2; break; }
            }
            if (rc || !count) { rc=2; break; }
            st=qa_commit(session,previous,cmd,count,&f);
        } else { rc=2; break; }
        if (st) {
            if (!attempt || st==QW_EKERNEL || st==QW_ENOMEM || st==QW_ESNAPSHOT) {
                fprintf(stderr,"quad: commit line %zu: %s\n",lineno,qw_status_str(st));
                rc=1;
            } else {
                refused++;
                if (!args->quiet) printf("refused=%s revision=%" PRIu64 " tick=%" PRId64 "\n",
                                        qw_status_str(st),previous,qw_now(qa_world(session)));
            }
        } else if (!args->quiet) print_frame(f);
        if (args->verify && ((!st && qa_apply(reader,f)) || !qa_verify(session))) { fprintf(stderr,"quad: journal and replay disagree\n"); rc=1; }
    }
    if (ferror(in)) rc=2;
    if (rc==2) fprintf(stderr,"quad: malformed batch at line %zu\n",lineno);
    if (!rc) {
        uint32_t size;
        qa_history(session,&size);
        printf("revisions=%" PRIu64 " tick=%" PRId64 " journal=%u refused=%u verified=%s\n",
               qa_revision(session),qw_now(qa_world(session)),size,refused,args->verify?"yes":"no");
    }
    qa_reader_free(reader);
    free(cmd);
    free(buf);
    if (owned) fclose(in);
    qa_close(session);
    return rc;
}
