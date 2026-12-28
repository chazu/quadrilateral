#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#include "plan_bench.h"
#include <time.h>

const Family cases[18]={
    {"persistent",256,SPARSE},{"persistent",8192,SPARSE},
    {"persistent",65536,SPARSE},{"persistent",262144,SPARSE},
    {"shift",1024,ALL},{"shift",1024,SPARSE},{"shift",65536,ALL},{"shift",65536,SPARSE},
    {"shift",65536,CLUSTER},{"shift",65536,SCATTER},{"shift",65536,DENSE},
    {"shift",65536,REENCODED},{"shift",65536,PROMOTION},{"checked",65536,SENSOR},
    {"coupled",65536,SPARSE},{"coupled",65536,ALL},{"rules",8192,JOIN},{"fidelity",8192,CYCLE}
};

uint64_t bench_ns(void)
{
    struct timespec t;
#ifdef CLOCK_MONOTONIC_RAW
    REQUIRE(!clock_gettime(CLOCK_MONOTONIC_RAW,&t));
#else
    REQUIRE(!clock_gettime(CLOCK_MONOTONIC,&t));
#endif
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}

static QIr *compile(Family family)
{
    char path[128], buf[32768], source[33000];
    snprintf(path,sizeof path,"tests/data/observe/%s.quad",family.law);
    FILE *file=fopen(path,"r");
    REQUIRE(file);
    size_t n=fread(buf,1,sizeof buf-1,file);
    REQUIRE(!ferror(file) && feof(file));
    fclose(file);
    buf[n]=0;
    char *at=strstr(buf,"lanes:");
    REQUIRE(at);
    at+=strlen("lanes:");
    char *end=at+strspn(at," 0123456789");
    REQUIRE(*end==',');
    *at=0;
    snprintf(source,sizeof source,"%s%u%s",buf,family.lanes,end);
    char *why=NULL;
    const char *name=path, *text=source;
    QIr *ir=qi_compile(&name,&text,1,NULL,&why);
    if (!ir) fprintf(stderr,"%s",why);
    REQUIRE(ir && ir->relation && ir->relation->lanes==family.lanes);
    free(why);
    return ir;
}

static uint64_t changes(const QpInput *a, const QpInput *b, unsigned n)
{
    if (!a) return 0;
    unsigned i=0,j=0;
    uint64_t changed=0;
    while (i<a->count || j<b->count) {
        unsigned x=i<a->count ? a->overrides[i].lane : n+QP_LANES;
        unsigned y=j<b->count ? b->overrides[j].lane : n+QP_LANES;
        QpEvidence left=x<=y ? a->overrides[i++].data : a->base;
        QpEvidence right=y<=x ? b->overrides[j++].data : b->base;
        changed+=memcmp(&left,&right,sizeof left)!=0;
        n--;
    }
    return changed+(memcmp(&a->base,&b->base,sizeof a->base) ? n : 0);
}

static void select_view(Workload *w, bool all, unsigned fields)
{
    Action *a=w->actions+w->requests++;
    a->select=(QpSelection){.fields=fields,.all=all,.count=all ? 0:3,.lanes=w->lanes};
}

static void generate(Workload *w, Family family)
{
    const QiRelation *r=w->ir->relation;
    unsigned n=r->lanes, fields=(1u<<r->outputs)-1, mask=(1u<<r->commands)-1;
    w->lanes[1]=n/2;
    w->lanes[2]=n-1;
    Shape shape=family.shape;
    select_view(w,shape==ALL || shape==CLUSTER || shape==SCATTER || shape==JOIN,fields);
    const QpInput *previous=NULL;
    for (unsigned t=0; t<w->steps; t++) {
        if (shape==PROMOTION && (t%16==8 || t%16==10)) select_view(w,t%16==8,fields);
        if (shape==CYCLE && (t%8==0 || t%8==7)) {
            unsigned j=0;
            while (j<r->outputs && strcmp(w->ir->observations[r->field[j]].name,"cycle")) j++;
            REQUIRE(j<r->outputs);
            select_view(w,false,t%8 ? fields : 1u<<j);
        }
        QpInput *in=&w->actions[w->requests++].in;
        in->time=t+1;
        in->base.command=(QpBits){t%2,mask};
        unsigned size=shape==SENSOR ? 0 : (shape==DENSE || shape==REENCODED) ? n/2 :
            (shape==CLUSTER || shape==SCATTER) ? n/128 : 1;
        QpOverride *patch=size ? calloc(size,sizeof *patch) : NULL;
        REQUIRE(!size || patch);
        in->overrides=patch;
        in->count=size;
        if (shape==SENSOR) {
            in->base=(QpEvidence){{1,1},{1-t%2,1}};
        } else if (shape==CLUSTER || shape==SCATTER) {
            in->base.command.value=0;
            for (unsigned i=0; i<size; i++) {
                unsigned lane=shape==CLUSTER ? (t*17%128)*size+i : 128*i+(t*17)%128;
                patch[i]=(QpOverride){lane,{{1,mask},{0,0}}};
            }
        } else if (shape==DENSE || shape==REENCODED) {
            for (unsigned i=0; i<size; i++) {
                unsigned lane=2*i+(shape==DENSE ? 0 : t%2);
                patch[i]=(QpOverride){lane,{{1-t%2,mask},{0,0}}};
            }
        } else if (shape==JOIN) {
            in->base.command.value=t%4;
            patch[0]=(QpOverride){(t*137)%n,{{3-t%4,mask},{0,0}}};
        } else {
            unsigned value=!strcmp(family.law,"coupled") ? t%2+2 : 1-t%2;
            patch[0]=(QpOverride){(t*157)%n,{{value,mask},{0,0}}};
        }
        w->differences+=changes(previous,in,n);
        previous=in;
        w->patches+=size;
        for (unsigned j=0; j<size; j++)
            if (!j || patch[j].lane/64!=patch[j-1].lane/64) w->blocks++;
    }
}

void prepare(Workload *w, Family family, bool quick)
{
    const char *names[]={"sparse","all","cluster","scatter","dense","reencoded","promotion","sensor","join","cycle"};
    *w=(Workload){.steps=quick ? 16 : STEPS};
    snprintf(w->name,sizeof w->name,"%s-%s-%u",family.law,names[family.shape],family.lanes);
    if (quick && family.lanes>512) family.lanes=512;
    uint64_t start=bench_ns();
    w->ir=compile(family);
    uint64_t compiled=bench_ns();
    generate(w,family);
    w->compile=compiled-start;
    w->generate=bench_ns()-compiled;
}

void finish(Workload *w)
{
    for (unsigned i=0; i<w->requests; i++) free((void *)w->actions[i].in.overrides);
    qi_free(w->ir);
}
