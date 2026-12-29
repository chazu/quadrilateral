/* Supper in Puddlewick. Run make village-example from the repository root.
 * The model computes the transfers. This host picks the weather and jobs. */
#include "quad/observe.h"
#include "quad/random.h"

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SHIFTS = 6, GUESTS = 9, SEATS = 3, BENCHES = (GUESTS + SEATS - 1) / SEATS };
enum Fig { STEW, PICKLE, GATHER, FIG_REST, FIG_JOBS };
enum Peg { BUILD, CHOP, PEG_REST };
static const enum Fig cellar[FIG_JOBS] = { STEW, PICKLE, GATHER, FIG_REST };
static const enum Fig woods[FIG_JOBS]  = { STEW, GATHER, PICKLE, FIG_REST };
static const char *const fig_name[] = { "stew", "pickle", "gather", "rest" };
static const char *const peg_name[] = { "build", "chop", "rest" };

typedef struct { enum Fig fig; enum Peg peg; } Jobs;
typedef struct { int baskets, logs, meals, benches; } Stores;
typedef struct { int guests, total; } Score;
typedef struct { Jobs jobs[SHIFTS]; Score score; } Plan;
typedef struct {
    QIr *ir;
    QWorld *worlds[SHIFTS + 1];
    const enum Fig *order;
    unsigned trials;
} Village;

static void check(QwStatus status, const char *operation)
{
    if (status != QW_OK) {
        fprintf(stderr, "%s: %s\n", operation, qw_status_str(status));
        exit(1);
    }
}

static int count(const QIr *ir, const QWorld *w, const char *name)
{
    QoValue v;
    check(qo_read(ir, w, qo_find(ir, name), &v), name);
    if (v.kind != QO_QUANTA || v.unit->scale != 0 || v.quanta.lo != v.quanta.hi ||
        v.quanta.lo < 0 || v.quanta.lo > INT_MAX) {
        fprintf(stderr, "%s: expected a nonnegative whole count\n", name);
        exit(1);
    }
    return (int)v.quanta.lo;
}

static Stores observe(const QIr *ir, const QWorld *w)
{
    return (Stores){ count(ir, w, "baskets"), count(ir, w, "logs"),
                     count(ir, w, "meals"), count(ir, w, "benches") };
}

/* Fig's preference stays fixed for the day. It only breaks ties. */
static const enum Fig *preference(const QIr *ir, const QWorld *w)
{
    QoValue v;
    check(qo_read(ir, w, qo_find(ir, "preference"), &v), "preference");
    if (v.kind != QO_TRUTH || v.truth == QO_UNKNOWN) {
        fprintf(stderr, "Set fig.prefersGathering to true or false.\n");
        exit(1);
    }
    return v.truth == QO_TRUE ? woods : cellar;
}

/* Jobs reserve their materials together before either villager starts. */
static bool allowed(Stores s, Jobs j)
{
    if ((j.fig == FIG_REST) != (s.meals >= GUESTS)) return false;
    if (j.fig == STEW && !s.baskets) return false;
    if ((j.fig == STEW) + (j.peg == BUILD) > s.logs) return false;

    bool enough = s.benches >= BENCHES;
    if (enough && j.peg == BUILD) return false;
    bool rest = enough && (s.logs > 0 || s.meals >= GUESTS);
    return (j.peg == PEG_REST) == rest;
}

static void set(QWorld *w, const char *path, bool on)
{
    check(qw_input(w, path, qi_point(on)), path);
}

static void work(QWorld *w, Jobs j, bool rain)
{
    set(w, "peg.rain", rain);
    set(w, "fig.stew", j.fig == STEW);
    set(w, "fig.pickle", j.fig == PICKLE);
    set(w, "fig.gather", j.fig == GATHER);
    set(w, "peg.build", j.peg == BUILD);
    set(w, "peg.chop", j.peg == CHOP);
    check(qw_run(w, qw_now(w) + 1000000), "advance one second");
}

static int minimum(int a, int b) { return a < b ? a : b; }

static Score score(Stores s)
{
    int meals = minimum(s.meals, GUESTS);
    int seats = s.benches >= BENCHES ? GUESTS : s.benches * SEATS;
    return (Score){ minimum(meals, seats), meals + seats };
}

static bool better(Score a, Score b)
{
    return a.guests > b.guests || (a.guests == b.guests && a.total > b.total);
}

/* Level zero is the live village. Each deeper level has its own trial
 * world. Start every alternative from the same parent snapshot. */
static Plan search(Village *v, int level, int depth, bool rain)
{
    QWorld *here = v->worlds[level];
    Stores s = observe(v->ir, here);
    if (level == depth) return (Plan){ .score = score(s) };

    void *bytes;
    size_t len;
    check(qw_snapshot(here, &bytes, &len), "save parent");
    Plan best = { .score.guests = -1 };
    for (int i = 0; i < FIG_JOBS; i++) {
        for (enum Peg p = BUILD; p <= PEG_REST; p++) {
            Jobs jobs = { v->order[i], p };
            if (!allowed(s, jobs)) continue;
            QWorld *next = v->worlds[level + 1];
            check(qw_restore(next, bytes, len), "restore trial");
            work(next, jobs, rain);
            v->trials++;
            /* The villagers expect dry weather on later shifts. */
            Plan candidate = search(v, level + 1, depth, false);
            if (better(candidate.score, best.score)) {
                best = candidate;
                best.jobs[level] = jobs;
            }
        }
    }
    free(bytes);
    return best;
}

static void explain(Plan plan, int depth)
{
    printf("  plan");
    for (int i = 0; i < depth; i++) {
        Jobs j = plan.jobs[i];
        printf(" %s/%s", fig_name[j.fig], peg_name[j.peg]);
    }
    printf("  guests=%d total=%d\n", plan.score.guests, plan.score.total);
}

static QIr *compile(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) { perror(path); exit(1); }
    char *text = NULL;
    size_t capacity = 0;
    /* Read the whole text. A NUL inside the file ends the read before EOF. */
    bool ok = getdelim(&text, &capacity, '\0', file) > 0 && feof(file) && !ferror(file);
    fclose(file);
    if (!ok) {
        fprintf(stderr, "%s: expected a readable, nonempty text file\n", path);
        free(text);
        exit(1);
    }
    const char *source = text;
    char *diagnostics = NULL;
    QIr *ir = qi_compile(&path, &source, 1, NULL, &diagnostics);
    free(text);
    if (diagnostics) fputs(diagnostics, stderr);
    free(diagnostics);
    if (!ir) exit(1);
    if (ir->tick_scale != -6) {
        fprintf(stderr, "The village clock needs microsecond ticks.\n");
        exit(1);
    }
    return ir;
}

static int usage(FILE *out)
{
    fputs("Usage: village [--seed N | --weather DRDDRD] [--depth N]\n"
          "               [--explain] [--model FILE]\n"
          "  --seed N    Draw rain with probability 1/3 per shift (default seed 1).\n"
          "  --weather   Supply six shifts, D for dry or R for rain.\n"
          "  --depth N   Plan 1 to 6 shifts, including this one (default 2).\n"
          "  --explain   Print each proposed plan and its predicted score.\n"
          "  --model     Read a variant of examples/village/supper.quad.\n", out);
    return out == stderr ? 2 : 0;
}

int main(int argc, char **argv)
{
    const char *path = "examples/village/supper.quad", *weather = NULL;
    uint64_t seed = 1;
    int depth = 2;
    bool show = false, seeded = false;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!strcmp(arg, "--help")) return usage(stdout);
        if (!strcmp(arg, "--explain")) { show = true; continue; }
        if (++i == argc) return usage(stderr);
        const char *value = argv[i];
        if (!strcmp(arg, "--model")) path = value;
        else if (!strcmp(arg, "--weather")) {
            if (strlen(value) != SHIFTS || strspn(value, "DR") != SHIFTS) return usage(stderr);
            weather = value;
        } else if (!strcmp(arg, "--depth")) {
            if (strlen(value) != 1 || *value < '1' || *value > '0' + SHIFTS) return usage(stderr);
            depth = *value - '0';
        } else if (!strcmp(arg, "--seed")) {
            if (!*value || strspn(value, "0123456789") != strlen(value)) return usage(stderr);
            errno = 0;
            uintmax_t n = strtoumax(value, NULL, 10);
            if (errno || n > UINT64_MAX) return usage(stderr);
            seed = n;
            seeded = true;
        } else return usage(stderr);
    }
    if (weather && seeded) return usage(stderr);

    Village v = { .ir = compile(path) };
    for (int i = 0; i <= depth; i++)
        check(qi_instantiate(v.ir, seed, NULL, &v.worlds[i], NULL), "build village");
    QWorld *live = v.worlds[0];
    v.order = preference(v.ir, live);
    QRStream sky = qr_stream(seed, 1, "puddlewick.rain");
    puts("shift sky   Fig     Peg    baskets logs meals benches guests");
    for (int t = 0; t < SHIFTS; t++) {
        QRCursor c = qr_cursor(&sky, t);
        bool rain = weather ? weather[t] == 'R' : qr_below(&c, 3) == 0;
        int horizon = minimum(depth, SHIFTS - t);
        Plan plan = search(&v, 0, horizon, rain);
        Jobs j = plan.jobs[0];
        work(live, j, rain);
        Stores s = observe(v.ir, live);
        printf("%5d %-5s %-7s %-6s %7d %4d %5d %7d %6d\n", t + 1, rain ? "rain" : "dry",
               fig_name[j.fig], peg_name[j.peg], s.baskets, s.logs, s.meals, s.benches,
               score(s).guests);
        if (show) explain(plan, horizon);
    }
    if (show) printf("Trial shifts: %u\n", v.trials);
    printf("Supper for %d of %d.\n", score(observe(v.ir, live)).guests, GUESTS);
    for (int i = 0; i <= depth; i++) qw_free(v.worlds[i]);
    qi_free(v.ir);
    return 0;
}
