#include "plan_cli.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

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

int plan_run(const QIr *ir, const PlanArgs *opt)
{
    const QiRelation *r = ir->relation;
    if (!r) { fprintf(stderr,"quad: joint evaluation requires a declared relation\n"); return 1; }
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
