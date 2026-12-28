#ifndef QUAD_PLAN_TEST_H
#define QUAD_PLAN_TEST_H
#include "quad/plan.h"
#include "test.h"
#include <stdlib.h>
#include <string.h>

static inline QIr *t_program(const char *text)
{
    const char *name = "production.quad";
    char *err = NULL;
    QIr *ir = qi_compile(&name,&text,1,NULL,&err);
    if (!ir) fprintf(stderr,"%s",err);
    free(err);
    CHECK(ir != NULL);
    return ir;
}

static inline QIr *t_fixture(const char *path)
{
    FILE *in = fopen(path,"r");
    CHECK(in != NULL);
    if (!in) return NULL;
    char src[32768];
    size_t n = fread(src,1,sizeof src-1,in);
    CHECK(feof(in) && !ferror(in));
    fclose(in);
    src[n] = '\0';
    return t_program(src);
}
#endif
