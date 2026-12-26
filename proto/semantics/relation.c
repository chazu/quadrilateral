#include "lab.h"
#include "quad/ir.h"

/* The oracle is a predicate, independent of QIr, propagation and the
 * transfer kernel. Quantify over both coordinates even for invalid pairs. */
typedef struct { int x, y, phase, tag; } Pair;

static Pair unpack(int i)
{
    return (Pair){ i/12, i/4%3, phase(i), tag(i) };
}

static bool permits(Pair p, int input, Pair q, int event)
{
    bool swap = input & 1, elapsed = input & 2;
    return p.x + p.y == 2 && q.x + q.y == 2 &&
           q.x == (swap ? p.y : p.x) &&
           (q.phase != p.phase) == swap && (q.tag != p.tag) == swap &&
           event == (elapsed && swap && p.phase);
}

static QWorld *compile_relation(void)
{
    const char *path = "proto/semantics/relation.quad";
    FILE *f = fopen(path, "rb");
    REQUIRE(f);
    char buf[4096];
    size_t len = fread(buf, 1, sizeof buf, f);
    REQUIRE(feof(f) && !ferror(f) && len < sizeof buf);
    buf[len] = 0;
    fclose(f);
    const char *source = buf;
    char *error = NULL;
    QIr *ir = qi_compile(&path, &source, 1, NULL, &error);
    if (!ir) fprintf(stderr, "%s\n", error);
    REQUIRE(ir);
    free(error);
    error = NULL;
    QWorld *w = NULL;
    QwStatus status = qi_instantiate(ir, 1, NULL, &w, &error);
    if (error) fprintf(stderr, "%s\n", error);
    free(error);
    REQUIRE(status == QW_OK && w);
    qi_free(ir);
    return w;
}

enum { X, Y, A, B, U, ELAPSED, PHASE, TAG, NEXT, MARK, EVENT, FIELDS };
static const char *paths[FIELDS] = {
    "step.x", "step.y", "step.a", "step.b", "input.u", "input.elapsed",
    "step.phase", "step.tag", "step.next", "step.mark", "step.event"
};

static int64_t value(int field, int v)
{
    return field == U ? (int64_t)v * 1000000000 : v;
}

/* Replace all query variables together. A negative entry is existential. */
static bool query(QNet *net, const QnCell *cells, const int *v)
{
    for (int i = 0; i < FIELDS; i++) {
        if (i >= ELAPSED) {
            NET(qn_stage_set(net, cells[i], v[i] < 0 ? 3 : 1u << v[i]));
        } else {
            QInterval range = {0, value(i, i == U ? 1 : 2)};
            NET(qn_stage(net, cells[i], v[i] < 0 ? range : qi_point(value(i, v[i]))));
        }
    }
    NET(qn_begin_epoch(net));
    QnStatus status = qn_propagate(net);
    REQUIRE(status == QN_OK || status == QN_CONTRADICTION);
    return status == QN_OK;
}

static bool admits(QNet *net, const QnCell *cells, const int *v)
{
    for (int i = 0; i < FIELDS; i++) {
        if (i >= ELAPSED) {
            if (!(qn_get_set(net, cells[i]) & (1u << v[i]))) return false;
        } else if (!qi_contains(qn_get(net, cells[i]), value(i, v[i]))) return false;
    }
    return true;
}

/* A specialized forward evaluator for the x coordinate. Use conservation
 * to transform an interval in constant time. Compare both implementations
 * to the exact set of outputs, even when its interval hull has a hole. */
static QInterval project_x(int lo, int hi, int u0, int u1)
{
    if (!u1) return (QInterval){lo,hi};
    if (u0) return (QInterval){2-hi,2-lo};
    return (QInterval){lo < 2-hi ? lo : 2-hi, hi > 2-lo ? hi : 2-lo};
}

static void check_ranges(const Relation *r, QNet *net, const QnCell *cells)
{
    int ranges = 0, covered = 0;
    for (int lo=0; lo<=2; lo++) for (int hi=lo; hi<=2; hi++)
        for (int u0=0; u0<=1; u0++) for (int u1=u0; u1<=1; u1++) {
            QInterval x = {lo,hi}, y = {2-hi,2-lo}, u = {value(U,u0),value(U,u1)};
            NET(qn_stage(net,cells[X],x));
            NET(qn_stage(net,cells[Y],y));
            NET(qn_stage(net,cells[U],u));
            NET(qn_stage(net,cells[A],((QInterval){0,2})));
            NET(qn_stage(net,cells[B],((QInterval){0,2})));
            for (int i=ELAPSED; i<FIELDS; i++) NET(qn_stage_set(net,cells[i],3));
            NET(qn_begin_epoch(net));
            NET(qn_propagate(net));
            QInterval compiled = qn_get(net,cells[A]), fast = project_x(lo,hi,u0,u1);
            int min = 3, max = -1;
            for (int s=0; s<STATES; s++) for (int k=0; k<INPUTS; k++) {
                if (s/4<lo || s/4>hi || k%2<u0 || k%2>u1) continue;
                int a = r->row[s][k].state/4;
                REQUIRE(qi_contains(compiled,a) && qi_contains(fast,a));
                if (a < min) min = a;
                if (a > max) max = a;
                covered++;
            }
            REQUIRE(fast.lo == min && fast.hi == max);
            ranges++;
        }
    printf("Interval coverage: %d input boxes, %d legal outputs checked against both evaluators\n",ranges,covered);
}

void check_relation(Relation *r)
{
    QWorld *w = compile_relation();
    QNet *net = qw_net(w);
    QnCell cells[FIELDS];
    for (int i = 0; i < FIELDS; i++) WORLD(qw_find(w, paths[i], &cells[i]));
    int rows = 0, candidates = 0;
    int successors[STATES][INPUTS] = {0}, predecessors[STATES][INPUTS] = {0};

    for (int i = 0; i < 36; i++) for (int j = 0; j < 36; j++)
        for (int u = 0; u < INPUTS; u++) for (int e = 0; e < 2; e++) {
            Pair p = unpack(i), q = unpack(j);
            int v[] = {p.x, p.y, q.x, q.y, u%2, u/2, p.phase, p.tag, q.phase, q.tag, e};
            candidates++;
            bool valid = permits(p, u, q, e);
            if (query(net, cells, v) != valid) {
                fprintf(stderr, "Relation mismatch before=%d after=%d input=%d event=%d\n", i,j,u,e);
                exit(1);
            }
            if (!valid) continue;
            rows++;
            int s = state(p.x,p.phase,p.tag), t = state(q.x,q.phase,q.tag);
            r->row[s][u] = (Outcome){t,e};
            successors[s][u]++;
            predecessors[t][u]++;

            /* Both directions must retain the exact projection. A third
             * query hides the control as well as the output. */
            int forward[] = {p.x,p.y,-1,-1,u%2,u/2,p.phase,p.tag,-1,-1,-1};
            int reverse[] = {-1,-1,q.x,q.y,u%2,u/2,-1,-1,q.phase,q.tag,-1};
            int partial[] = {p.x,p.y,-1,-1,-1,-1,-1,-1,-1,-1,-1};
            REQUIRE(query(net,cells,forward) && admits(net,cells,v));
            REQUIRE(query(net,cells,reverse) && admits(net,cells,v));
            REQUIRE(query(net,cells,partial) && admits(net,cells,v));
        }
    for (int s = 0; s < STATES; s++) for (int u = 0; u < INPUTS; u++)
        REQUIRE(successors[s][u] == 1 && predecessors[s][u] == 1);
    printf("Source vs independent relation: %d candidates, %d rows, %d projection checks\n",
           candidates, rows, 3*rows);
    check_ranges(r,net,cells);
    qw_free(w);
}
