#include <math.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kernels.h"
#include "quad/ir.h"
#include "quad/observe.h"
#include "plan_cli.h"
#include "quad/world.h"

/* quad: a command-line tool for Quadrilateral source.
 *
 *   quad check FILE...             reports the errors of a content
 *   quad ir FILE...                prints the IR (docs/adr/0016)
 *   quad explain FILE...           reports plan eligibility and dependencies
 *   quad transfers FILE...         prints each transfer of each kernel, also one
 *                                  that no interaction in source states
 *   quad run FILE... [options]     builds a world and prints its values
 *
 * Options of run:
 *   --until TIME    runs the world to this time: 1000s, 20min, 2h, 1d
 *   --every TIME    prints a row at each step of this length
 *   --show PATHS    the cells to print, with commas: roomA.temperature,wall.power
 *   --observe NAMES print named observations (a comma list or *)
 *   --seed N        the seed of the world (the default is 1)
 *   --switch P=M@T  switches the phenomenon P to its model M at the time T, with
 *                   the map that the content gives: roomB=fine@200s
 *   --set C=V@T     gives the cell C the value V at the time T, as an input of
 *                   the application: roomB.visible=true@200s. For a quantity,
 *                   V is a number in the coherent unit of its dimension
 *   --group         the world steps the flows of the interactions with a rate
 *                   as one group (a prototype, ADR 0009 section 9)
 *   --laws          no kernel computes a law: each law of a library type runs
 *                   as the content states it (ADR 0029)
 *   --check-kernels each law runs, and the world compares each kernel
 *                   operation with its law. A difference stops the run
 *
 * The tool knows the standard set of kernels (kernels/kernels.h). A library
 * type names an operation of one of them, as in `evaluator: "heat.conduction"`.
 *
 * Without --until, run prints each cell after propagation, with no time
 * step. A value is in the coherent unit of its dimension. */

static void usage(void)
{
    fputs("usage: quad check FILE...\n"
          "       quad ir FILE...\n"
          "       quad explain FILE... [--observe NAME,NAME]\n"
          "       quad transfers FILE...\n"
          "       quad run FILE... [--until TIME] [--every TIME] [--show PATH,PATH] [--seed N]\n"
          "                        [--switch PHENOMENON=MODEL@TIME]... [--set CELL=VALUE@TIME]... [--group]\n"
          "                        [--laws] [--check-kernels] [--observe NAME,NAME] [--changes] [--scan]\n"
          "       quad run FILE... --joint [--from X|*] [--input C[:R]] [--to Y|*]\n"
          "       quad run FILE... --commit FILE|- [--verify] [--quiet] [--workers N]\n"
          "       quad run FILE... --trace FILE|- [--verify] [--quiet] [--policy NAME] [--promotion-budget N] [--workers N]\n"
          "Finite policies are incremental (default), continuous, deferred, composed, fidelity and auto.\n"
          "Word policies are continuous (default), incremental, deferred and auto.\n"
          "A time is a number and a unit: 1000s, 20min, 2h, 1d.\n",
          stderr);
}

static char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    size_t n=0, capacity=4096;
    char *s=malloc(capacity);
    if (!s) { fclose(f); return NULL; }
    for (;;) {
        size_t got=fread(s+n,1,capacity-1-n,f);
        if (ferror(f) || memchr(s+n,0,got)) { free(s); fclose(f); return NULL; }
        n+=got;
        if (feof(f)) break;
        if (!got || capacity>SIZE_MAX/2) { free(s); fclose(f); return NULL; }
        capacity*=2;
        char *next=realloc(s,capacity);
        if (!next) { free(s); fclose(f); return NULL; }
        s=next;
    }
    fclose(f);
    s[n]=0;
    return s;
}

/* A time in ticks of the world, or -1. The tick is 10^scale seconds. */
static int64_t parse_time(const char *text, int scale)
{
    char *end;
    double v = strtod(text, &end);
    if (end == text || v < 0) return -1;
    double unit = !strcmp(end, "s") || !*end ? 1 : !strcmp(end, "ms") ? 1e-3 : !strcmp(end, "min") ? 60
                  : !strcmp(end, "h") ? 3600 : !strcmp(end, "d") ? 86400 : -1;
    if (unit < 0) return -1;
    double ticks = v * unit;
    for (int i = scale; i < 0; i++) ticks *= 10;
    for (int i = scale; i > 0; i--) ticks /= 10;
    return ticks > 9e18 ? -1 : (int64_t) (ticks + 0.5);
}

static const QiCell *find_cell(const QIr *ir, const char *path)
{
    for (uint32_t i = 0; i < ir->ncells; i++)
        if (!strcmp(ir->cells[i].path, path)) return &ir->cells[i];
    return NULL;
}

/* The value of a cell as text: 303.15, 2.5 .. 3, or open | closed. */
static void format_value(const QIr *ir, QWorld *w, const QiCell *c, char *out, size_t len)
{
    if (c->domain == QI_SET) {
        const QiEnum *en = &ir->enums[c->kind];
        uint64_t mask = qw_get_set(w, c->path);
        size_t n = 0;
        out[0] = 0;
        for (uint32_t a = 0; a < en->natoms && n < len; a++)
            if (mask >> a & 1) n += (size_t) snprintf(out + n, len - n, "%s%s", n ? " | " : "", en->atoms[a]);
        return;
    }
    if (c->domain == QI_FLOAT && ir->kinds[c->kind].floating) {
        qd_format_interval(qw_get_dec(w, c->path), out, len);    /* a value of 18 digits (ADR 0028) */
        return;
    }
    qi_format_interval(qw_get(w, c->path), ir->kinds[c->kind].scale, out, len);
}

static const char *cell_unit(const QIr *ir, const QiCell *c)
{
    return c->domain == QI_SET ? "" : qi_unit(ir->kinds[c->kind].dimension);
}

/* Reports a failed run. For a contradiction, it names the law that could not
 * hold and shows the values of that law. The network adds the propagators of
 * the IR first, in their order, so a number of a propagator is an index. */
static void report(const QIr *ir, QWorld *w, int64_t ticks)
{
    QnCell where;
    uint32_t prop;
    char text[256], at[sizeof text + sizeof " at  s"] = "";
    if (ticks > 0) {
        q_format_decimal(ticks, ir->tick_scale, text, sizeof text);
        snprintf(at, sizeof at, " at %s s", text);
    }
    if (!qn_contradicted(qw_net(w), &where) || !qn_contradicted_by(qw_net(w), &prop) || prop >= ir->nprops) {
        fprintf(stderr, "quad:%s %s\n", at, qw_error(w));
        return;
    }
    const QiProp *p = &ir->props[prop];
    fprintf(stderr, "quad:%s a law cannot hold with these values: %s: %s\n", at, p->name, p->law);
    if (p->file) fprintf(stderr, "  the law is at %s:%d\n", p->file, p->line);
    for (int i = 0; i < 3; i++) {
        if (p->cell[i] == QI_NONE) continue;
        const QiCell *c = &ir->cells[p->cell[i]];
        format_value(ir, w, c, text, sizeof text);
        fprintf(stderr, "  %s%s = %s %s\n", c->path, c->inner ? " (an inner value of the law)" : "", text, cell_unit(ir, c));
    }
    /* A flow can take a stock to exactly zero, because a stock has whole
     * quanta and the last quantum moves. A law that divides by the stock, or
     * that needs a part of it, cannot hold then. That is a defect of the
     * content: a law must hold for an empty stock also (quad-svw). */
    for (int i = 0; i < 3; i++) {
        if (p->cell[i] == QI_NONE) continue;
        const QiCell *c = &ir->cells[p->cell[i]];
        if (!c->stock) continue;
        QInterval v = qw_get(w, c->path);
        if (v.lo != 0 || v.hi != 0) continue;
        fprintf(stderr, "  hint: the stock %s is empty. A flow can take a stock to exactly zero, and this law cannot hold then.\n"
                        "  Write the law so that it holds for an empty stock also.\n", c->path);
        return;
    }
    /* A transfer changed a stock of the law, and each other field of the law
     * keeps one value at every time. Then the type has no @derived for the
     * field that the laws compute (ADR 0019). */
    bool stock = false;
    char fixed[512] = "";
    for (int i = 0; i < 3; i++) {
        if (p->cell[i] == QI_NONE) continue;
        const QiCell *c = &ir->cells[p->cell[i]];
        if (c->stock) stock = true;
        else if (!c->derived && c->domain == QI_INTERVAL && c->base.lo == c->base.hi)
            snprintf(fixed + strlen(fixed), sizeof fixed - strlen(fixed), "%s%s", *fixed ? ", " : "", c->path);
    }
    if (stock && ticks > 0 && *fixed)
        fprintf(stderr, "  hint: a transfer changed the stock, and these fields keep their values at every time: %s.\n"
                        "  If the laws compute one of them from the stock, mark it with @derived in its type.\n", fixed);
}

/* Each transfer of each kernel: the stocks, if the kernel conserves the
 * quantity, and the interaction in source that states the transfer. A
 * transfer that source does not state is in the list also (ADR 0021
 * section 6). */
static void show_transfers(const QIr *ir)
{
    size_t wk = 6, wt = 8, wf = 4, wto = 2;
    for (int pass = 0; pass < 2; pass++) {
        if (pass) printf("%-*s  %-*s  %-*s  %-*s  %-9s  %s\n", (int) wk, "kernel", (int) wt, "transfer", (int) wf, "from",
                         (int) wto, "to", "conserved", "stated by");
        for (uint32_t i = 0; i < ir->nkernels; i++) {
            const QiKernelUse *k = &ir->kernels[i];
            const QiPhen *ph = &ir->phens[k->phen];
            char who[300];
            snprintf(who, sizeof who, "%s%s%s: %s", ph->name, k->model == QI_NONE ? "" : ".",
                     k->model == QI_NONE ? "" : ph->models[k->model], k->kernel);
            for (uint32_t t = 0; t < k->ntransfers; t++) {
                const QiTransfer *tr = &k->transfers[t];
                const char *from = tr->from == QI_NONE ? "outside" : ir->cells[tr->from].path;
                const char *to = tr->to == QI_NONE ? "outside" : ir->cells[tr->to].path;
                if (!pass) {
                    if (strlen(who) > wk) wk = strlen(who);
                    if (strlen(tr->name) > wt) wt = strlen(tr->name);
                    if (strlen(from) > wf) wf = strlen(from);
                    if (strlen(to) > wto) wto = strlen(to);
                } else
                    printf("%-*s  %-*s  %-*s  %-*s  %-9s  %s\n", (int) wk, who, (int) wt, tr->name, (int) wf, from, (int) wto,
                           to, tr->conserved ? "yes" : "no", tr->stated ? tr->stated : "-");
            }
        }
    }
}

/* A switch of a model that --switch asks for, or an input that --set asks
 * for: then `phen` is the path of the cell and `model` is the value. */
typedef struct { char phen[128], model[128]; const char *when; int64_t at; bool done, set; } Switch;

/* The largest number of --switch and --set options of one run. */
#define MAX_INPUTS 256

/* Gives a cell a value from the text of --set. False with a message. */
static bool set_input(const QIr *ir, QWorld *w, const Switch *in)
{
    const QiCell *c = find_cell(ir, in->phen);
    if (!c) {
        fprintf(stderr, "quad: --set %s=%s@%s: no cell %s. `quad ir` lists the cells\n", in->phen, in->model, in->when, in->phen);
        return false;
    }
    QwStatus st;
    if (c->domain == QI_SET) {
        const QiEnum *en = &ir->enums[c->kind];
        uint64_t mask = 0;
        for (uint32_t a = 0; a < en->natoms; a++)
            if (!strcmp(en->atoms[a], in->model)) mask = (uint64_t) 1 << a;
        if (!mask) {
            fprintf(stderr, "quad: --set %s=%s@%s: %s is not an atom of the cell\n", in->phen, in->model, in->when, in->model);
            return false;
        }
        st = qw_input_set(w, c->path, mask);
    } else {
        int scale = ir->kinds[c->kind].scale;
        const char *split = strstr(in->model, "..");
        size_t n = split ? (size_t)(split - in->model) : strlen(in->model);
        QInterval value;
        QStatus status = q_parse_decimal(in->model, n, scale, &value.lo);
        if (!status && split)
            status = q_parse_decimal(split+2, strlen(split+2), scale, &value.hi);
        else if (!status) value.hi = value.lo;
        if (status || !qi_valid(value)) {
            fprintf(stderr, "quad: --set %s=%s@%s needs an ordered interval or point at scale %d\n",
                    in->phen, in->model, in->when, scale);
            return false;
        }
        st = qw_input(w, c->path, value);
    }
    if (st != QW_OK) fprintf(stderr, "quad: --set %s=%s@%s: %s\n", in->phen, in->model, in->when, qw_error(w));
    return st == QW_OK;
}

/* Makes each switch whose time is not after `t`, in the order of the times.
 * False with a report if the run or a switch fails. */
static bool switches_to(const QIr *ir, QWorld *w, Switch *sw, size_t nsw, int64_t t)
{
    for (;;) {
        Switch *next = NULL;
        for (size_t i = 0; i < nsw; i++)
            if (!sw[i].done && sw[i].at <= t && (!next || sw[i].at < next->at)) next = &sw[i];
        if (!next) return true;
        next->done = true;
        if (qw_run(w, next->at) != QW_OK) {
            report(ir, w, next->at);
            return false;
        }
        if (next->set) {
            if (!set_input(ir, w, next)) return false;
        } else if (qi_switch(ir, w, next->phen, next->model) != QW_OK) {
            fprintf(stderr, "quad: --switch %s=%s@%s: %s\n", next->phen, next->model, next->when, qw_error(w));
            return false;
        }
    }
}

static bool preview(const QIr *ir, QWorld *w, const bool *selected)
{
    for (uint32_t i=0; i<ir->nobservations; i++) {
        const QiObservation *q=ir->observations+i;
        if (!selected[i] || q->mode!=QI_FORECAST) continue;
        QwStatus st=qw_preview(w,q->owner,false);
        if (st && st!=QW_EINAPPLICABLE) {
            fprintf(stderr,"quad: forecast %s: %s\n",q->name,qw_error(w));
            return false;
        }
    }
    return true;
}

static bool observations(const QIr *ir, QWorld *w, const bool *selected, bool table)
{
    if (!preview(ir,w,selected)) return false;
    for (uint32_t i = 0; i < ir->nobservations; i++) if (selected[i]) {
        QoValue v;
        if (qo_read(ir, w, i, &v) != QW_OK) {
            fprintf(stderr, "quad: cannot read %s\n", ir->observations[i].name);
            return false;
        }
        char text[512];
        qo_format(v, text, sizeof text);
        if (table) printf("  %14s", text);
        else printf("%s  %s\n", ir->observations[i].name, text);
    }
    return true;
}

static bool changes_at(const QIr *ir, QWorld *w, const bool *selected, QoStream *stream)
{
    if (!preview(ir,w,selected)) return false;
    const QoFrame *f;
    QwStatus status = qo_sample(stream, w, selected, &f);
    if (status != QW_OK) {
        fprintf(stderr, "quad: observation failed: %s\n", qw_status_str(status));
        return false;
    }
    printf("@%" PRIu64 " subscription=%" PRIu64 " lineage=%" PRIu64 " previous=%" PRIu64
           " tick=%" PRId64 " snapshot=%u changes=%u reads=%u invalidations=%u\n",
           f->revision, f->subscription, f->lineage, f->previous, f->time, f->snapshot, f->count, f->reads, f->invalidations);
    for (uint32_t i = 0; i < f->count; i++) {
        const QoChange *c = &f->changes[i];
        char value[512];
        if (c->remove.kind != QO_ABSENT) {
            qo_format(c->remove, value, sizeof value);
            printf("- %s %s\n", ir->observations[c->field].name, value);
        }
        if (c->add.kind != QO_ABSENT) {
            qo_format(c->add, value, sizeof value);
            printf("+ %s %s\n", ir->observations[c->field].name, value);
        }
    }
    print_relations(ir->relations, &f->relations);
    return true;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        usage();
        return 2;
    }
    const char *cmd = argv[1];
    bool check = !strcmp(cmd, "check"), show_ir = !strcmp(cmd, "ir"), run = !strcmp(cmd, "run");
    bool transfers = !strcmp(cmd, "transfers"), explain = !strcmp(cmd,"explain");
    if (!check && !show_ir && !run && !transfers && !explain) {
        usage();
        return 2;
    }
    const char *names[64], *until_text = NULL, *every_text = NULL, *show = NULL, *observe = NULL;
    char *sources[64];
    size_t n = 0, nsw = 0;
    uint64_t seed = 1;
    Switch sw[MAX_INPUTS];
    bool group = false, changes = false, scan = false;
    PlanArgs plan = {0};
    QiOptions options = { 0 };
    options.kernels = qk_standard(&options.nkernels);
    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        if (run && !strcmp(a, "--verify")) { plan.verify = true; continue; }
        if (run && !strcmp(a, "--quiet")) { plan.quiet = true; continue; }
        if (run && !strcmp(a, "--joint")) { plan.joint = true; continue; }
        if (run && !strcmp(a, "--scan")) { scan = changes = true; continue; }
        if (run && !strcmp(a, "--changes")) { changes = true; continue; }
        if (run && !strcmp(a, "--group")) {
            group = true;
            continue;
        }
        if (run && !strcmp(a, "--laws")) {
            options.laws_only = true;
            continue;
        }
        if (run && !strcmp(a, "--check-kernels")) {
            options.check_operations = true;
            continue;
        }
        bool opt = !strncmp(a, "--", 2);
        if (opt && ((!run && !(explain && !strcmp(a,"--observe"))) || i + 1 >= argc)) {
            usage();
            return 2;
        }
        if (!strcmp(a, "--workers")) {
            int64_t value;
            i++;
            if (q_parse_decimal(argv[i],strlen(argv[i]),0,&value)!=Q_OK || value<1 || value>QP_WORKERS) {
                fprintf(stderr,"quad: expected 1..%d workers\n",QP_WORKERS);
                return 2;
            }
            plan.workers=(unsigned)value;
        } else if (!strcmp(a, "--promotion-budget")) {
            int64_t value;
            i++;
            if (q_parse_decimal(argv[i],strlen(argv[i]),0,&value)!=Q_OK || value<=0) return 2;
            plan.promotion_limit=(uint64_t)value;
        } else if (!strcmp(a, "--commit")) plan.commit = argv[++i];
        else if (!strcmp(a, "--policy")) plan.policy = argv[++i];
        else if (!strcmp(a, "--trace")) plan.trace = argv[++i];
        else if (!strcmp(a, "--from")) plan.from = argv[++i];
        else if (!strcmp(a, "--to")) plan.to = argv[++i];
        else if (!strcmp(a, "--input")) plan.input = argv[++i];
        else if (!strcmp(a, "--until")) until_text = argv[++i];
        else if (!strcmp(a, "--every")) every_text = argv[++i];
        else if (!strcmp(a, "--show")) show = argv[++i];
        else if (!strcmp(a, "--observe")) observe = argv[++i];
        else if (!strcmp(a, "--seed")) seed = strtoull(argv[++i], NULL, 10);
        else if (!strcmp(a, "--switch") || !strcmp(a, "--set")) {
            const char *v = argv[++i], *eq = strchr(v, '='), *at = eq ? strchr(eq, '@') : NULL;
            if (!at || eq == v || at == eq + 1 || !at[1] || nsw == MAX_INPUTS || eq - v > 127 || at - eq > 127) {
                fprintf(stderr, "quad: %s needs NAME=VALUE@TIME, for example roomB=fine@200s. --switch and --set together "
                                "can be there %d times\n", a, MAX_INPUTS);
                return 2;
            }
            memset(&sw[nsw], 0, sizeof sw[nsw]);
            sw[nsw].set = !strcmp(a, "--set");
            memcpy(sw[nsw].phen, v, (size_t) (eq - v));
            memcpy(sw[nsw].model, eq + 1, (size_t) (at - eq - 1));
            sw[nsw++].when = at + 1;
        }
        else if (opt) {
            fprintf(stderr, "quad: unknown option %s\n", a);
            return 2;
        } else if (n<64) names[n++]=a;
        else { fprintf(stderr,"quad: at most 64 source files per invocation\n"); return 2; }
    }
    if (!n) {
        usage();
        return 2;
    }
    for (size_t i=0; i<n; i++) {
        sources[i]=read_file(names[i]);
        if (!sources[i]) {
            fprintf(stderr,"quad: cannot read %s as source text\n",names[i]);
            for (size_t j=0; j<i; j++) free(sources[j]);
            return 2;
        }
    }

    char *diag = NULL;
    QIr *ir = qi_compile(names, (const char *const *) sources, n, &options, &diag);
    fputs(diag, stderr);
    free(diag);
    for (size_t i = 0; i < n; i++) free(sources[i]);
    if (!ir) return 1;
    if (!ir->nphens && !ir->ntimelines && !ir->word)
        fprintf(stderr, "quad: note: the content has no phenomenon. An instance is in the world if its type is below "
                        "#Phenomenon, as in `#Room: #Phenomenon & { ... }`\n");
    if (check) {
        printf("ok: %u phenomena, %u cells, %u laws and kernels\n", ir->nphens, ir->ncells, ir->nprops + ir->nkernels + !!ir->word);
        qi_free(ir);
        return 0;
    }
    if (show_ir) {
        char *text = qi_text(ir);
        fputs(text, stdout);
        free(text);
        qi_free(ir);
        return 0;
    }

    if (explain) {
        const QiRelation *r = ir->relation;
        unsigned mask = r ? (1u<<r->outputs)-1 : 0;
        bool ok = true;
        if (observe && strcmp(observe,"*")) {
            mask = 0;
            char *names = strdup(observe);
            if (!names || !r) ok=false;
            for (char *name = ok ? strtok(names,",") : NULL; name; name=strtok(NULL,",")) {
                uint32_t q = qo_find(ir,name), j=0;
                while (j<r->outputs && r->field[j]!=q) j++;
                if (j==r->outputs || (mask & (1u<<j))) { ok=false; break; }
                mask |= 1u<<j;
            }
            free(names);
            if (!mask) ok=false;
        }
        char *text = !ok ? NULL : r ? qp_explain(ir,mask) : qi_text(ir);
        if (text) fputs(text,stdout);
        else { fprintf(stderr,"quad: invalid observation selection\n"); ok=false; }
        free(text);
        qi_free(ir);
        return ok ? 0 : 2;
    }

    if (transfers) {
        show_transfers(ir);
        qi_free(ir);
        return 0;
    }

    if ((ir->word || ir->bridge) && !plan.trace && !plan.joint) {
        fprintf(stderr,"quad: use --trace for synchronous boundary commands\n");
        qi_free(ir);
        return 2;
    }
    plan.options=&options;
    plan.seed=seed;
    if (plan.workers && !plan.trace && !plan.commit) { usage(); qi_free(ir); return 2; }
    if (plan.promotion_limit && (!plan.trace || !plan.policy ||
        !strcmp(plan.policy,"continuous") || !strcmp(plan.policy,"incremental"))) {
        fprintf(stderr,"quad: --promotion-budget needs an explicit replay or switching policy\n");
        qi_free(ir);
        return 2;
    }
    if (plan.trace && plan.policy && ir->ntimelines && !ir->relation && !ir->bridge) {
        fprintf(stderr,"quad: a timeline trace uses the world scheduler and takes no --policy\n");
        qi_free(ir);
        return 2;
    }
    if (plan.commit) {
        bool bad=plan.joint || plan.from || plan.to || plan.input || plan.trace || plan.policy ||
                 nsw || until_text || every_text || show || observe || changes || group;
        if (bad) usage();
        int result=bad ? 2 : commit_trace(ir,&options,seed,&plan);
        if (!result && plan.workers) printf("workers=1 partitions=1 mode=authoritative journal\n");
        qi_free(ir);
        return result;
    }
    if (plan.joint || plan.from || plan.to || plan.input || plan.trace || plan.verify || plan.quiet || plan.policy) {
        bool bad = (plan.trace ? (plan.joint || plan.from || plan.to || plan.input) :
                    (!plan.joint || plan.verify || plan.quiet || plan.policy)) || nsw || until_text || every_text || show || observe || changes || group;
        if (bad) usage();
        int result;
        if (bad) result = 2;
        else if (plan.trace && (ir->affine || ir->word || ir->bridge)) result=symbolic_trace(ir,&plan);
        else if (plan.trace && ir->ntimelines && !ir->relation) {
            QWorld *world = NULL;
            result = qi_instantiate(ir,seed,&options,&world,NULL) ? 1 : time_trace(ir,world,&plan);
            qw_free(world);
        } else result = plan_run(ir,&plan);
        if (!result && plan.workers && (!ir->relation || ir->bridge))
            printf("workers=1 partitions=1 mode=%s\n",qp_serial_reason(ir));
        qi_free(ir);
        return result;
    }

    int64_t until = until_text ? parse_time(until_text, ir->tick_scale) : 0;
    int64_t every = every_text ? parse_time(every_text, ir->tick_scale) : until;
    if (until < 0 || every < 0 || (until_text && every == 0)) {
        fprintf(stderr, "quad: a time is a number and a unit, for example 1000s or 20min\n");
        qi_free(ir);
        return 2;
    }

    for (size_t i = 0; i < nsw; i++) {
        sw[i].at = parse_time(sw[i].when, ir->tick_scale);
        if (sw[i].at < 0 || !until_text || sw[i].at > until) {
            fprintf(stderr, "quad: %s %s=%s@%s: the time must be a time of the run, so --until must give a later time\n",
                    sw[i].set ? "--set" : "--switch", sw[i].phen, sw[i].model, sw[i].when);
            qi_free(ir);
            return 2;
        }
    }

    bool *selected = calloc(ir->nobservations + 1, sizeof *selected);
    if (!selected) { qi_free(ir); return 1; }
    if (observe && strcmp(observe, "*")) {
        char *list = strdup(observe);
        bool ok = list && *list;
        for (char *p = ok ? strtok(list, ",") : NULL; p; p = strtok(NULL, ",")) {
            uint32_t i = qo_find(ir, p);
            if (i == QI_NONE || selected[i]) { ok = false; break; }
            selected[i] = true;
        }
        free(list);
        if (!ok) {
            fprintf(stderr, "quad: invalid observation list %s\n", observe);
            free(selected);
            qi_free(ir);
            return 2;
        }
    } else if (observe || !show) {
        for (uint32_t i = 0; i < ir->nobservations; i++) selected[i] = true;
    }

    /* the cells to print: the ones that --show names, or every field */
    size_t capacity = show ? 1 : (size_t)ir->ncells+1;
    if (show) for (const char *s=show; *s; s++) capacity+=*s==',';
    const QiCell **cols = calloc(capacity, sizeof *cols);
    if (!cols) { free(selected); qi_free(ir); return 1; }
    size_t ncols = 0;
    if (show) {
        char *list = strdup(show);
        if (!list) { free(cols); free(selected); qi_free(ir); return 1; }
        for (char *p = strtok(list, ","); p; p = strtok(NULL, ",")) {
            const QiCell *c = find_cell(ir, p);
            if (!c) {
                fprintf(stderr, "quad: no cell %s. `quad ir` lists the cells\n", p);
                free(list);
                free(cols);
                free(selected);
                qi_free(ir);
                return 2;
            }
            cols[ncols++] = c;
        }
        free(list);
    } else if (!ir->nobservations && !observe) {
        for (uint32_t i = 0; i < ir->ncells; i++)
            if (!ir->cells[i].inner) cols[ncols++] = &ir->cells[i];
    }

    QWorld *w = NULL;
    char *error = NULL;
    if (qi_instantiate_group(ir, seed, &options, group, &w, &error) != QW_OK) {
        fprintf(stderr, "quad: %s\n", error ? error : "cannot build the world");
        free(error);
        free(cols);
        free(selected);
        qi_free(ir);
        return 1;
    }
    int status = 0;
    char text[512];
    if (changes) {
        QoStream *stream = qo_subscribe(ir, 1, 1);
        if (stream) qo_force_scan(stream, scan);
        if (!stream || !ir->nobservations || show) {
            fprintf(stderr, "quad: --changes needs declared observations and cannot include --show\n");
            status = 1;
        }
        int64_t t = 0;
        while (!status) {
            if (!switches_to(ir, w, sw, nsw, t) || qw_run(w, t) != QW_OK ||
                !changes_at(ir, w, selected, stream)) {
                status = 1;
                break;
            }
            if (t >= until) break;
            t += every < until - t ? every : until - t;
        }
        qo_unsubscribe(stream);
    } else if (!until_text) {
        /* the values after propagation, one cell on each line */
        if (qw_run(w, 0) != QW_OK) {
            report(ir, w, 0);
            status = 1;
        }
        size_t width = 0;
        for (size_t i = 0; i < ncols; i++)
            if (strlen(cols[i]->path) > width) width = strlen(cols[i]->path);
        for (size_t i = 0; i < ncols && !status; i++) {
            format_value(ir, w, cols[i], text, sizeof text);
            printf("%-*s  %s %s\n", (int) width, cols[i]->path, text, cell_unit(ir, cols[i]));
        }
        if (!status && !observations(ir, w, selected, false)) status = 1;
    } else {
        /* a table: one row for each step */
        printf("%-10s", "time [s]");
        for (size_t i = 0; i < ncols; i++) {
            const char *u = cell_unit(ir, cols[i]);
            snprintf(text, sizeof text, "%s%s%s%s", cols[i]->path, *u ? " [" : "", u, *u ? "]" : "");
            printf("  %*s", 14, text);
        }
        for (uint32_t i = 0; i < ir->nobservations; i++)
            if (selected[i]) printf("  %14s", ir->observations[i].name);
        putchar('\n');
        for (int64_t t = 0; !status; t += every < until-t ? every : until-t) {
            if (!switches_to(ir, w, sw, nsw, t)) {
                status = 1;
                break;
            }
            if (qw_run(w, t) != QW_OK) {
                report(ir, w, t);
                status = 1;
                break;
            }
            q_format_decimal(t, ir->tick_scale, text, sizeof text);
            printf("%-10s", text);
            for (size_t i = 0; i < ncols; i++) {
                const char *u = cell_unit(ir, cols[i]);
                size_t head = strlen(cols[i]->path) + (*u ? strlen(u) + 3 : 0);
                format_value(ir, w, cols[i], text, sizeof text);
                printf("  %*s", (int) (head > 14 ? head : 14), text);
            }
            if (!observations(ir, w, selected, true)) status = 1;
            putchar('\n');
            if (t >= until) break;
        }
    }
    free(selected);
    free(cols);
    qw_free(w);
    qi_free(ir);
    return status;
}
