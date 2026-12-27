#include "check.h"

void diagnostics(Front *f)
{
    for (size_t i=0; i<f->diags.n; i++) fprintf(stderr,"%s\n",f->diags.v[i].msg);
}

Front *load_source(const char *path, const char *extra)
{
    FILE *file = fopen(path,"rb");
    if (!file) { perror(path); exit(1); }
    char buf[8192];
    size_t n = fread(buf,1,sizeof buf,file);
    if (n==sizeof buf || !feof(file) || ferror(file) || memchr(buf,0,n)) {
        fprintf(stderr,"Expected a text source under %zu bytes in %s\n",sizeof buf,path);
        exit(1);
    }
    fclose(file);
    buf[n] = 0;
    const char *names[] = {path,"generated.quad"}, *src[] = {buf,extra};
    Front *f = qf_new();
    if (!qf_load(f,names,src,extra ? 2 : 1)) {
        diagnostics(f);
        exit(1);
    }
    return f;
}

/* qf_unify checks structure. A structural evaluator must not silently
 * discard a separate law on the instance or an inherited subrecord. */
bool structural_only(const Front *f,const InstInfo *instance)
{
    QfRecUses uses={0};
    qf_records(f,instance->node,&instance->ariths,&uses);
    bool ok=!uses.n;
    qf_records_free(&uses);
    return ok;
}
