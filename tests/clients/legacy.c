/* This client uses only the public API of 5ccb0ee. It runs unchanged
 * against the earlier and current libraries. */
#include "quad/ir.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    const char *name="legacy.quad";
    const char *src="#Law:#Phenomenon & {x:%count, y:%count @derived, law:.y == 2*.x+1}\n"
                    "unit:#Law & {x:5}\n";
    QIr *ir=qi_compile(&name,&src,1,NULL,NULL);
    QWorld *world=NULL;
    if (!ir || qi_instantiate(ir,3,NULL,&world,NULL)) return 1;
    qi_free(ir);
    if (qw_run(world,4)) return 1;
    QInterval v=qw_get(world,"unit.y");
    printf("initial=%" PRId64 "..%" PRId64 " hash=%" PRIx64 "\n",v.lo,v.hi,qw_hash(world));
    void *bytes=NULL;
    size_t size;
    if (qw_snapshot(world,&bytes,&size)) return 1;
    if (argc==2) {
        FILE *fp=fopen(argv[1],"wb");
        if (!fp || fwrite(bytes,1,size,fp)!=size || fclose(fp)) return 1;
    }
    if (qw_input(world,"unit.x",(QInterval){7,10}) || qw_run(world,9)) return 1;
    v=qw_get(world,"unit.y");
    printf("changed=%" PRId64 "..%" PRId64 " hash=%" PRIx64 "\n",v.lo,v.hi,qw_hash(world));
    if (qw_restore(world,bytes,size)) return 1;
    printf("restored=%" PRId64 " bytes=%zu hash=%" PRIx64 "\n",qw_now(world),size,qw_hash(world));
    free(bytes);
    qw_free(world);
    return 0;
}
