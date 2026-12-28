/* A reader reconstructs a joint answer using only signed revisions.
 * Build with make observer-example from the repository root. */
#include "quad/plan.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

static QwStatus receive(QpReplica *reader, const QpFrame *frame)
{
    QwStatus st=qp_apply(reader,frame);
    if (!st) printf("revision=%" PRIu64 " time=%" PRId64 " answers=%" PRIx64 " revised=%u\n",
                    frame->revision,frame->time,qp_tuples(reader,0),frame->corrections);
    return st;
}

int main(void)
{
    const char *path="examples/observation-history.quad";
    FILE *file=fopen(path,"rb");
    if (!file) { perror(path); return 1; }
    char text[4096];
    size_t n=fread(text,1,sizeof text-1,file);
    bool complete=feof(file) && !ferror(file);
    fclose(file);
    if (!complete) return 1;
    text[n]=0;
    const char *source=text;
    char *diagnostics=NULL;
    QIr *program=qi_compile(&path,&source,1,NULL,&diagnostics);
    if (diagnostics) fputs(diagnostics,stderr);
    free(diagnostics);
    if (!program) return 1;

    QpMonitor *monitor=qp_open(program,1);
    QpReplica *reader=qp_replica(program->relation,1);
    const QpFrame *frame;
    QpSelection selection={.fields=3,.all=true};
    QwStatus st=!monitor || !reader ? QW_ENOMEM : qp_select(monitor,&selection,&frame);
    if (!st) st=receive(reader,frame);

    /* Unreported command and reading. Both values remain possible. */
    QpInput first={.time=2};
    if (!st) st=qp_advance(monitor,&first,&frame);
    if (!st) st=receive(reader,frame);

    /* The second input fixes the latest bit. A late reading of the
     * first step also determines the previous bit at time five. */
    QpInput second={.time=5,.base.command={.value=1,.known=1}};
    if (!st) st=qp_advance(monitor,&second,&frame);
    if (!st) st=receive(reader,frame);
    if (!st) st=qp_correct(monitor,1,0,(QpBits){.value=1,.known=1},&frame);
    if (!st) st=receive(reader,frame);
    if (st) fprintf(stderr,"%s\n",qw_status_str(st));
    qp_release(reader);
    qp_close(monitor);
    qi_free(program);
    return st!=QW_OK;
}
