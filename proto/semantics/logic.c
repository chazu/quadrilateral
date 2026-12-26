#include "lab.h"

static void consistency(void) {
    QNet *n = qn_new();
    REQUIRE(n);
    QnCell b[3];
    for (int i = 0; i < 3; ++i) NET(qn_set_cell(n, 1, 2, 3, &b[i]));
    for (int i = 0; i < 3; ++i) NET(qn_not(n, b[i], b[(i+1)%3]));
    QnStatus status = qn_propagate(n);
    int solutions = 0;
    for (int v = 0; v < 8; ++v) {
        int a = v & 1, x = (v >> 1) & 1, y = (v >> 2) & 1;
        solutions += (a == !x && x == !y && y == !a);
    }
    REQUIRE(solutions == 0 && status == QN_OK);
    printf("Odd cycle: QN_OK=%d, masks=%" PRIu64 ",%" PRIu64 ",%" PRIu64 ", assignments=%d\n",
        status == QN_OK, qn_get_set(n,b[0]), qn_get_set(n,b[1]), qn_get_set(n,b[2]), solutions);
    qn_free(n);
}

/* Deliberately exercise the public helper outside the usual compiler-generated use.
   This does not establish that the compiler emits overlapping writers. */
static int order(int reverse) {
    QNet *n = qn_new();
    REQUIRE(n);
    QType t = qtype_make(0, qdim_none(), 0);
    QnCell z, x[2];
    NET(qn_cell(n, &t, qi_top(), &z));
    for (int i = 0; i < 2; ++i) NET(qn_cell(n, &t, qi_point(i), &x[i]));
    for (int i = 0; i < 2; ++i) {
        QnCell a = x[i ^ reverse];
        NET(qn_compute(n, QN_COPY, z, a, a, NULL));
    }
    NET(qn_propagate(n));
    QInterval r = qn_get(n,z);
    REQUIRE(r.lo == r.hi);
    qn_free(n);
    return (int)r.lo;
}

/* All unordered pairs of (NOT, AND, OR) constraints with replacement on
   three labelled booleans. Include aliases, cycles and all nonempty bases.
   Concrete truth tables are independent of QNet. Mask bit 0 means false. */
typedef struct { int op, z, a, b; } Law;
static int holds(Law l, int v) {
    int a = (v >> l.a) & 1, b = (v >> l.b) & 1, z = (v >> l.z) & 1;
    return z == (l.op == 0 ? !a : l.op == 1 ? (a && b) : (a || b));
}
static void install(QNet *n, Law l, QnCell *c) {
    if (l.op == 0) NET(qn_not(n,c[l.z],c[l.a]));
    if (l.op == 1) NET(qn_and(n,c[l.z],c[l.a],c[l.b]));
    if (l.op == 2) NET(qn_or(n,c[l.z],c[l.a],c[l.b]));
}
static int closure(Law a, Law b, const int *base, int *out) {
    QNet *n = qn_new();
    REQUIRE(n);
    QnCell c[3];
    for (int i=0; i<3; ++i) NET(qn_set_cell(n,1,2,base[i],&c[i]));
    install(n,a,c);
    install(n,b,c);
    QnStatus status = qn_propagate(n);
    REQUIRE(status == QN_OK || status == QN_CONTRADICTION);
    for (int i=0; i<3; ++i) out[i] = status == QN_OK ? (int)qn_get_set(n,c[i]) : 0;
    qn_free(n);
    return status == QN_OK;
}
/* Check one application, before the agenda can run the law again.
 * Collapse all contradictions to bottom in the domain inclusion order. */
static void check_operators(const Law *laws, int count)
{
    int checked = 0;
    for (int i = 0; i < count; i++) {
        int in[27][3], out[27][3];
        for (int d = 0; d < 27; d++) {
            QNet *net = qn_new();
            REQUIRE(net);
            QnCell c[3];
            for (int k = 0, code = d; k < 3; k++, code /= 3) {
                in[d][k] = 1 + code % 3;
                NET(qn_set_cell(net, 1, 2, in[d][k], &c[k]));
            }
            install(net, laws[i], c);
            qn_set_budget(net, 1);
            QnStatus st = qn_propagate(net);
            REQUIRE(st == QN_BUDGET || st == QN_CONTRADICTION || st == QN_OK);
            REQUIRE(qn_runs(net) == 1);
            for (int k = 0; k < 3; k++) {
                out[d][k] = st == QN_CONTRADICTION ? 0 : (int)qn_get_set(net, c[k]);
                REQUIRE(!(out[d][k] & ~in[d][k]));
            }
            qn_free(net);
        }
        for (int d = 0; d < 27; d++) for (int e = 0; e < 27; e++) {
            bool subset = true;
            for (int k = 0; k < 3; k++) if (in[d][k] & ~in[e][k]) subset = false;
            if (!subset) continue;
            for (int k = 0; k < 3; k++) REQUIRE(!(out[d][k] & ~out[e][k]));
            checked++;
        }
    }
    printf("Single Boolean operators: %d ordered domain pairs, monotone and contracting\n", checked);
}

static void enumerate(void) {
    Law laws[63];
    int count=0, cases=0, unsat=0, missed=0, wider=0, unsound=0, different=0;
    for (int op=0; op<3; ++op)
        for (int z=0; z<3; ++z)
            for (int a=0; a<3; ++a)
                for (int b=0; b<(op ? 3 : 1); ++b) laws[count++] = (Law){op,z,a,b};
    REQUIRE(count==63);
    check_operators(laws,count);
    for (int i=0; i<count; ++i) for (int j=i; j<count; ++j) for (int d=0; d<27; ++d) {
        int base[3]={1+d%3,1+(d/3)%3,1+d/9}, exact[3]={0}, f[3], r[3];
        ++cases;
        for (int v=0; v<8; ++v) {
            if (!holds(laws[i],v) || !holds(laws[j],v)) continue;
            int valid=1;
            for (int k=0; k<3; ++k) valid &= (base[k] >> ((v>>k)&1)) & 1;
            if (valid) for (int k=0; k<3; ++k) exact[k] |= 1 << ((v>>k)&1);
        }
        int ok=closure(laws[i],laws[j],base,f);
        int rev=closure(laws[j],laws[i],base,r);
        int diff=ok!=rev, loss=0, extra=0;
        for (int k=0; k<3; ++k) {
            diff |= f[k]!=r[k];
            loss |= exact[k] & ~(f[k]&r[k]);
            extra |= (f[k]|r[k]) & ~exact[k];
        }
        different += !!diff;
        unsound += !!loss;
        unsat += !exact[0];
        missed += !exact[0] && (ok || rev);
        wider += exact[0] && !!extra;
    }
    printf("Boolean pairs: cases=%d, unsound=%d, differing=%d, unsat=%d, undetected=%d, satisfiable with extra values=%d\n",
        cases,unsound,different,unsat,missed,wider);
    REQUIRE(cases == 54432 && !unsound && !different && missed && wider);
}


void check_logic(void)
{
    enumerate();
    consistency();
    int a = order(0), b = order(1);
    REQUIRE(a != b);
    printf("Conflicting one-way copies: %d versus %d\n", a, b);
}
