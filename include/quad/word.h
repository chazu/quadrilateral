#ifndef QUAD_WORD_H
#define QUAD_WORD_H
#include "quad/plan.h"
#include "quad/symbolic.h"

/* Opt-in recurrence on a periodic ring. Each tap reads the previous
 * boundary. The current command supplies a*(site+1)+b, modulo 2^32. */
enum { QX_RADIUS=2, QX_TAPS=5, QX_TERMS=64, QX_HISTORY=64 };
typedef struct { uint32_t a,b; } QxDrive;
typedef struct { uint32_t powers, coefficient; } QiTerm;
typedef struct { uint32_t n; QiTerm v[QX_TERMS]; } QiPolynomial;
typedef struct { char op; uint32_t value; } QiInstruction;
typedef enum { QX_UNPROVED, QX_PERSISTENT, QX_SHORT, QX_SUFFICIENT } QxRecovery;
typedef struct QiWord {
    const char *name, *law, *equation;
    unsigned width, sites, seed, history;
    bool wrapping, periodic, previous_taps, current_drive;
    unsigned reads, deps, radius, gain, bound;
    QxRecovery recovery; /* a proved bound survives a short cache */
    bool parity, invariant, closed;
    uint32_t sum_scale, sum_drive, sum_bias;
    const QiInstruction *source; /* postfix expression for left minus right */
    unsigned length;
    QiPolynomial step; /* powers occupy four bits per tap, then four for drive */
} QiWord;

/* Every connection samples one predicate on the settled interval
 * before the finite transition. A wire conveys evidence only. */
typedef struct {
    const char *name;
    uint32_t observation, command;
} QiEvidencePort;
typedef struct QiBridge {
    uint32_t count, owned;
    QiEvidencePort port[QP_COMMANDS];
} QiBridge;

typedef struct { const char *path, *kind; QInterval value; } QxInput;
typedef struct { unsigned command, reading; } QxPacket;
typedef struct {
    uint64_t step;
    QxDrive drive;
    QxPacket affine;
    QpEvidence finite;
    unsigned commands; /* mask of feasible whole commands before the finite law */
} QxSample;

typedef enum { QX_KEEP, QX_NONE, QX_POINT, QX_TOTAL, QX_ALL } QxWatch;
typedef struct {
    bool advance;
    QxDrive drive;
    QxWatch watch;
    uint32_t site;
    const QxInput *inputs; /* base replacements in declared quanta */
    uint32_t count;
    const QxPacket *affine; /* NULL omits both bits */
    QpEvidence finite; /* cannot supply a port-owned command bit */
    const char *owner, *model; /* optional explicit physical switch */
} QxRequest;
typedef struct {
    uint64_t revision, step;
    QxWatch watch;
    uint32_t site, value;
    const uint32_t *all;
    QpPolicy policy;
    uint64_t work, scans, restored;
    size_t retained, transient;
    const QoFrame *observations; /* subscription 1 in a mixed session */
    const QoValue *values;       /* observations in IR order */
    const QxBelief *belief;
    unsigned target;
    uint64_t states, tuples, added, removed;
    QxSample sample;
} QxFrame;

typedef struct QxSession QxSession;
/* Evaluate the resolved source equality on the complete previous row. */
QwStatus qx_reference(const QiWord *law, const uint32_t *previous, unsigned site,
                      QxDrive command, uint32_t *result);
/* Keep the compiled program and kernel registry alive. The returned
 * world and frame are borrowed until the next successful request. */
QwStatus qx_open(const QIr *ir, const QpOptions *options, bool verify, QxSession **out);
QwStatus qx_request(QxSession *s, const QxRequest *q, const QxFrame **out);
QwStatus qx_sample(const QxSession *s, uint64_t step, QxSample *out);
const QWorld *qx_world(const QxSession *s);
void qx_close(QxSession *s);
#endif
