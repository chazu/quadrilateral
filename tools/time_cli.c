#include "plan_cli.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool integer(const char *s, int64_t *out)
{
    return q_parse_decimal(s,strlen(s),0,out)==Q_OK;
}

static QwStatus action(QWorld *w, const QIr *ir, uint32_t *id, unsigned n, char **v)
{
    if (n==2 && !strcmp(v[0],"clock")) {
        unsigned i=qt_find(ir,v[1]);
        if (i==QI_NONE) return QW_ENAME;
        *id=i;
        return QW_OK;
    }
    if (n==1 && !strcmp(v[0],"seal")) return qt_seal(w,*id);
    int64_t at;
    if (n<2 || !integer(v[1],&at) || at<0) return QW_ETYPE;
    if (n==3 && !strcmp(v[0],"correct") && !strcmp(v[2],"?")) return qt_correct(w,*id,at,NULL);
    if (n==3) {
        int64_t value;
        if (!integer(v[2],&value) || value<0) return QW_ETYPE;
        if (!strcmp(v[0],"input") && value<=1000000) return qt_announce(w,*id,at,(uint32_t)value);
        if (!strcmp(v[0],"advance")) {
            QtPermit permit;
            if (qt_latest(w,*id,&permit) || (uint64_t)at!=permit.revision) return QW_EINAPPLICABLE;
            return qt_advance(w,&permit,value);
        }
        return QW_ETYPE;
    }
    QInterval bound;
    if (n==4 && (!integer(v[2],&bound.lo) || !integer(v[3],&bound.hi))) return QW_ETYPE;
    if (!strcmp(v[0],"correct") && n==4) return qt_correct(w,*id,at,&bound);
    if (!strcmp(v[0],"sample") && n==4) return qt_sample(w,*id,at,bound);
    if (!strcmp(v[0],"predict") && (n==2 || n==4)) {
        QtPermit permit;
        return qt_predict(w,*id,at,n==4 ? &bound : NULL,&permit);
    }
    return QW_ETYPE;
}

int time_trace(const QIr *ir, QWorld *w, const PlanArgs *args)
{
    bool owned=strcmp(args->trace,"-")!=0;
    FILE *in=owned ? fopen(args->trace,"rb") : stdin;
    if (!in) { perror(args->trace); return 2; }
    uint32_t id=0;
    int rc=0;
    char *line=NULL;
    size_t cap=0, lineno=0;
    ssize_t length;
    QoStream *s=qo_subscribe(ir,1,2);
    QoReplica *replica=args->verify ? qo_replica(ir,1) : NULL;
    if (!s || (args->verify && !replica) || qw_run(w,0)!=QW_OK) rc=1;
    while (!rc && (length=getline(&line,&cap,in))>=0) {
        lineno++;
        if (memchr(line,0,length)) { rc=2; break; }
        line[strcspn(line,"#")]=0;
        char *v[8];
        unsigned n=0;
        for (char *op=strtok(line," \t\r\n"); op; op=strtok(NULL," \t\r\n")) {
            if (n==8) { rc=2; break; }
            v[n++]=op;
        }
        if (!n || rc) continue;
        QwStatus st=action(w,ir,&id,n,v);
        const QoFrame *f=NULL;
        if (!st) st=qo_sample(s,w,NULL,&f);
        if (!st && replica) {
            st=qo_apply(replica,f);
            for (uint32_t i=0; !st && i<ir->nobservations; i++) {
                QoValue check;
                if (qo_read(ir,w,i,&check) || !qo_equal(check,*qo_at(replica,i))) st=QW_ESNAPSHOT;
            }
        }
        if (st) {
            fprintf(stderr,"quad: time trace line %zu: %s\n",lineno,qw_status_str(st));
            rc=1;
        } else if (!args->quiet) {
            printf("@%" PRIu64 " tick=%" PRId64 " changes=%u\n",f->revision,f->time,f->count);
            for (unsigned j=0; j<f->count; j++) {
                const QoChange *c=&f->changes[j];
                const char *name=ir->observations[c->field].name;
                char text[512];
                if (c->remove.kind!=QO_ABSENT) {
                    qo_format(c->remove,text,sizeof text);
                    printf("- %s %s\n",name,text);
                }
                if (c->add.kind!=QO_ABSENT) {
                    qo_format(c->add,text,sizeof text);
                    printf("+ %s %s\n",name,text);
                }
            }
            print_relations(ir->relations,&f->relations);
        }
    }
    if (ferror(in)) rc=2;
    if (!rc) printf("tick=%" PRId64 " verified=%s\n",qw_now(w),args->verify?"yes":"no");
    free(line);
    qo_unsubscribe(s); qo_release(replica);
    if (owned) fclose(in);
    return rc;
}
