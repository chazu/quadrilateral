/* The runner of the regression cases (tests/regress/run.sh).
 *
 *   runner FILE... --until SEC --every SEC --show a.x,b.y [--from SEC] [--set cell=value@SEC]...
 *
 * It compiles the source files and runs the world with stops. For each cell
 * of --show it prints the value at the end, and the smallest and the largest
 * value at the stops after --from. It prints the count of the boundaries.
 * It reads each change of a stock from the change log, and it prints the
 * lowest value of each stock that was below zero at a boundary. It prints
 * the net change of each conserved kind and the hash of the world.
 *
 * QUAD_GROUP=1 in the environment turns the group step on (ADR 0027).
 * The runner knows the standard set of kernels (ADR 0029). QUAD_LAWS=1 runs
 * each law with no kernel, and QUAD_CHECK=1 compares each kernel operation
 * with its law. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernels.h"
#include "quad/ir.h"
#include "quad/network.h"
#include "quad/world.h"

static char *slurp(const char *p)
{
    FILE *f = fopen(p, "rb");
    if (!f) { fprintf(stderr, "cannot read %s\n", p); exit(2); }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    char *s = malloc((size_t) n + 1); size_t got = fread(s, 1, (size_t) n, f); s[got] = 0; fclose(f);
    return s;
}

int main(int argc, char **argv)
{
    const char *names[16], *src[16], *show = "", *sets[16];
    size_t n = 0, nsets = 0;
    double until = 0, every = 0, from = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--until")) until = atof(argv[++i]);
        else if (!strcmp(argv[i], "--every")) every = atof(argv[++i]);
        else if (!strcmp(argv[i], "--from")) from = atof(argv[++i]);
        else if (!strcmp(argv[i], "--show")) show = argv[++i];
        else if (!strcmp(argv[i], "--set")) sets[nsets++] = argv[++i];
        else { names[n] = argv[i]; src[n] = slurp(argv[i]); n++; }
    }
    char *diag = NULL;
    QiOptions options = { 0 };
    options.kernels = qk_standard(&options.nkernels);
    const char *lenv = getenv("QUAD_LAWS"), *cenv = getenv("QUAD_CHECK");
    options.laws_only = lenv && !strcmp(lenv, "1");
    options.check_operations = cenv && !strcmp(cenv, "1");
    QIr *ir = qi_compile(names, src, n, &options, &diag);
    if (!ir) { fprintf(stderr, "%s", diag); return 1; }
    QWorld *w = NULL; char *err = NULL;
#ifdef QI_HAS_GROUP
    const char *genv = getenv("QUAD_GROUP");
    if (qi_instantiate_group(ir, 1, &options, genv && !strcmp(genv, "1"), &w, &err) != QW_OK) { fprintf(stderr, "%s\n", err ? err : "no world"); return 1; }
#else
    if (qi_instantiate(ir, 1, &options, &w, &err) != QW_OK) { fprintf(stderr, "%s\n", err ? err : "no world"); return 1; }
#endif
    char cells[16][128]; int scale[16]; size_t nc = 0;
    char *list = strdup(show);
    for (char *p = strtok(list, ","); p && nc < 16; p = strtok(NULL, ",")) {
        snprintf(cells[nc], sizeof cells[nc], "%s", p);
        scale[nc] = 0;
        for (uint32_t c = 0; c < ir->ncells; c++)
            if (!strcmp(ir->cells[c].path, p)) scale[nc] = ir->kinds[ir->cells[c].kind].scale;
        nc++;
    }
    qw_log_changes(w, true);
    int64_t *low = calloc(ir->ncells, sizeof *low), *net = calloc(ir->nkinds, sizeof *net);
    uint32_t *of = NULL; size_t nof = 0;      /* the IR cell of each cell of the network, by its path */
    uint64_t stockchanges = 0;
    double lo[16], hi[16], last[16];
    for (size_t c = 0; c < nc; c++) { lo[c] = INFINITY; hi[c] = -INFINITY; last[c] = NAN; }
    int done[16] = { 0 };
    int status = 0;
    for (double t = 0; ; t = t + every > until ? until : t + every) {
        /* the inputs whose time is not after t, in the order of the list */
        for (size_t s = 0; s < nsets; s++) {
            char cell[128]; double v, at;
            if (done[s] || sscanf(sets[s], "%127[^=]=%lf@%lf", cell, &v, &at) != 3 || at > t) continue;
            done[s] = 1;
            if (qw_run(w, (int64_t) llround(at * 1e6)) != QW_OK) { status = 1; break; }
            int sc = 0;
            for (uint32_t c = 0; c < ir->ncells; c++)
                if (!strcmp(ir->cells[c].path, cell)) sc = ir->kinds[ir->cells[c].kind].scale;
            if (qw_input(w, cell, qi_point((int64_t) llround(v * pow(10, -sc)))) != QW_OK) { fprintf(stderr, "input: %s\n", qw_error(w)); status = 1; break; }
        }
        if (status || qw_run(w, (int64_t) llround(t * 1e6)) != QW_OK) { fprintf(stderr, "run: %s\n", qw_error(w)); status = 1; break; }
        {
            size_t nl = 0;
            const QwChange *ch = qw_changes(w, &nl);
            for (size_t k = 0; k < nl; k++) {
                if (ch[k].kind != QW_CHANGE_STOCK) continue;
                if (ch[k].cell >= nof) {
                    size_t m = ch[k].cell + 64;
                    of = realloc(of, m * sizeof *of);
                    for (size_t j = nof; j < m; j++) of[j] = UINT32_MAX - 1;
                    nof = m;
                }
                if (of[ch[k].cell] == UINT32_MAX - 1) {
                    of[ch[k].cell] = UINT32_MAX;
                    const char *path = qw_cell_path(w, ch[k].cell);
                    for (uint32_t c = 0; path && c < ir->ncells; c++)
                        if (!strcmp(ir->cells[c].path, path)) { of[ch[k].cell] = c; break; }
                }
                uint32_t c = of[ch[k].cell];
                if (c == UINT32_MAX) continue;
                stockchanges++;
                if (ch[k].after.lo < low[c]) low[c] = ch[k].after.lo;
                net[ir->cells[c].kind] += ch[k].amount;
            }
            qw_changes_discard(w, UINT64_MAX);
        }
        for (size_t c = 0; c < nc; c++) {
            QInterval v = qw_get(w, cells[c]);
            double x = ((double) v.lo + (double) v.hi) / 2 * pow(10, scale[c]);
            last[c] = x;
            if (t >= from) { if (x < lo[c]) lo[c] = x; if (x > hi[c]) hi[c] = x; }
        }
        if (t >= until) break;
    }
    for (size_t c = 0; c < nc; c++) printf("%s end %.9g min %.9g max %.9g | ", cells[c], last[c], lo[c], hi[c]);
    printf("boundaries %llu runs %llu%s\n", (unsigned long long) qw_boundaries(w), (unsigned long long) qn_runs(qw_net(w)), status ? " FAILED" : "");
    int below = 0;
    for (uint32_t c = 0; c < ir->ncells; c++)
        if (low[c] < 0) {
            printf("  BELOW ZERO %s: lowest %.9g\n", ir->cells[c].path, (double) low[c] * pow(10, ir->kinds[ir->cells[c].kind].scale));
            below++;
        }
    printf("  stocks below zero at a boundary: %d | stock changes %llu | hash %016llx\n", below, (unsigned long long) stockchanges, (unsigned long long) qw_hash(w));
    for (uint32_t k = 0; k < ir->nkinds; k++)
        if (ir->kinds[k].conserved && net[k]) printf("  net change of %s: %.9g\n", ir->kinds[k].name, (double) net[k] * pow(10, ir->kinds[k].scale));
    return status;
}
