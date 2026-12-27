#include "check.h"
#include "history.h"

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

int main(void)
{
    if (getenv("QUAD_SWITCH_ONLY")) { switching(); return 0; }
    if (getenv("QUAD_HISTORY_ONLY") || getenv("QUAD_RESTART_ONLY") || getenv("QUAD_AFFINE_ONLY")) {
        history(getenv("QUAD_HISTORY_BENCH")!=NULL);
        return 0;
    }
    if (getenv("QUAD_RECOVERY_ONLY")) { recovery(); return 0; }
    if (getenv("QUAD_MOVING_ONLY") || getenv("QUAD_INFER_ONLY")) {
        moving(getenv("QUAD_MOVING_BENCH")!=NULL);
        return 0;
    }
    dynamic(getenv("QUAD_DYNAMIC_BENCH")!=NULL);
    if (getenv("QUAD_DYNAMIC_ONLY") || getenv("QUAD_NONLINEAR_ONLY")) return 0;
    moving(false);
    relations();
    observers();
    limits();
    structures();
    recovery();
    history(false);
    switching();
    return 0;
}
