#ifndef QUAD_KERNEL_H
#define QUAD_KERNEL_H

/* The kernel interface (docs/adr/0009).
 *
 * A kernel gives a static contract and a table of functions (QkKernel). The
 * host gives a table of services (QkHost). Neither side sees the other's data
 * structures: QkInstance belongs to the kernel and QkCall to the host.
 * QInterval and QRCursor are the Quadrilateral types in the interface, and
 * ADR 0001 and ADR 0002 fix their layouts. An operation of a kernel that
 * reports rates (ADR 0029) also has QDecIv, the range of numbers of 18 digits
 * of ADR 0028.
 *
 * A kernel refers to a slot by its index in its own `slots` array and to a
 * transfer by its index in `transfers`. Values cross the interface in the
 * slot's declared scale. Time crosses it in ticks of the world's clock.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "quad/decimal.h"
#include "quad/quantity.h"
#include "quad/random.h"

#define QK_ABI_VERSION 1
#define QK_NONE        UINT32_MAX
#define QK_NO_TIME     INT64_MAX

typedef struct QkInstance QkInstance;
typedef struct QkCall     QkCall;

typedef enum {
    QK_IN,      /* read */
    QK_OUT,     /* read and write; published through a port */
    QK_STATE,   /* read and write; not conserved */
    QK_STOCK,   /* read; changed only by transfers */
    QK_LINK,    /* another phenomenon's stock; a transfer endpoint only */
} QkRole;

typedef struct {
    const char *name;        /* feature path relative to the phenomenon */
    QkRole      role;
    const char *dimension;   /* q_parse_dim grammar */
    int8_t      scale;
    QInterval   valid;       /* in the slot's scale; {Q_NINF, Q_INF} for no limit */
} QkSlot;

typedef struct {
    const char *name;
    uint32_t    from, to;    /* slot indices or QK_NONE */
    bool        conserved;
} QkTransfer;

enum {
    QK_EVOLVE    = 1,
    QK_MAP       = 2,
    QK_NARROW    = 4,
    QK_RATES     = 8,    /* model exchange: the kernel has operations that report rates (ADR 0029) */
    QK_STATELESS = 16,
    QK_PORTABLE  = 32,
};

typedef enum { QK_OK = 0, QK_INAPPLICABLE, QK_ERROR } QkResult;

/* Absolute times in ticks. QK_NO_TIME means no limit or no event. */
typedef struct { int64_t horizon, event_lo, event_hi; } QkPrediction;

typedef struct QkHost {
    uint32_t  abi_version, size;
    QInterval (*read)(QkCall *call, uint32_t slot);
    int       (*write)(QkCall *call, uint32_t slot, int64_t value);        /* OUT, STATE; advance, map */
    int       (*transfer)(QkCall *call, uint32_t transfer, int64_t amount); /* advance, map */
    int       (*tell)(QkCall *call, uint32_t slot, QInterval range);      /* narrow */
    int       (*assume)(QkCall *call, uint32_t slot, QInterval range);    /* predict */
    QRCursor  (*random)(QkCall *call, const char *stream);
    int64_t   (*now)(QkCall *call);
    int8_t    (*tick_scale)(QkCall *call);
    void      (*log)(QkCall *call, const char *message);

    /* Set slots (ADR 0012). A slot whose dimension is "atoms" binds to a set
     * cell. A kernel checks that `size` covers these fields before it uses
     * them. */
    int       (*atom)(QkCall *call, uint32_t slot, const char *name);   /* the atom's index, or -1 */
    uint64_t  (*read_set)(QkCall *call, uint32_t slot);                /* the mask of possible atoms */
    int       (*write_atom)(QkCall *call, uint32_t slot, uint32_t atom); /* OUT, STATE; advance, map */
} QkHost;

/* --- an operation of a kernel that reports rates (ADR 0029) ------------------------- */

/* A kernel with the flag QK_RATES is for a domain of physics. It has
 * operations, and it does not advance itself. An operation computes the
 * law of a library type: content names it as "<kernel>.<operation>", as in
 * `evaluator: "heat.conduction"`.
 *
 * An operation has slots. It reads a slot with the role QK_IN, and it
 * computes a slot with the role QK_OUT. The name of a slot is a feature path
 * relative to the marked thing. The scale and the valid range of a slot have
 * no meaning: each value is a range of numbers of 18 digits, in the unit of
 * the dimension of the slot.
 *
 * The host collects each marked thing of the world, and it calls `rates`
 * with all of them: the table has one row for each thing. in[s][r] is the
 * value of the slot s in the row r, and out[s][r] is where the operation
 * puts its result. The host calls at each read of the laws, also at a trial
 * state and over the path of a step. So an input is a range, and the result
 * must contain each value that the law gives for inputs in their ranges.
 *
 * An operation is a function of its table and of nothing else: no state, no
 * time, and no random draw. `laws` names the laws of the type that the
 * operation computes, by the name of their field. The host does not run the
 * propagators of those laws while the kernel is in use. */
typedef struct {
    uint32_t             n;      /* the count of the rows */
    const QDecIv *const *in;     /* [slot][row]. NULL for a slot with the role QK_OUT */
    QDecIv *const       *out;    /* [slot][row]. NULL for a slot with the role QK_IN */
} QkTable;

typedef struct {
    const char        *name;     /* conduction */
    const QkSlot      *slots;
    uint32_t           nslots;
    const char *const *laws;
    uint32_t           nlaws;
    void             (*rates)(const QkTable *table);
} QkOperation;

typedef struct QkKernel {
    uint32_t          abi_version, size, qr_version;
    const char       *name;
    uint32_t          flags;
    const QkSlot     *slots;
    uint32_t          nslots;
    const QkTransfer *transfers;
    uint32_t          ntransfers;

    /* self is this table, so that one implementation can serve several
     * generated contracts, for example one for each cell count */
    QkResult (*create)(const struct QkKernel *self, const QkHost *host, QkCall *call, QkInstance **out);
    void     (*destroy)(QkInstance *inst);
    QkResult (*predict)(QkInstance *inst, QkCall *call, QkPrediction *out);
    /* `to` can be any time up to the horizon. Other kernels cause boundaries
     * too, so advance must give the right result for any step length, and
     * change discrete state only at its own event times. */
    QkResult (*advance)(QkInstance *inst, QkCall *call, int64_t to);
    QkResult (*map)(QkInstance *inst, QkCall *call);
    void     (*narrow)(QkInstance *inst, QkCall *call);
    size_t   (*save)(QkInstance *inst, void *buf, size_t len);
    QkResult (*restore)(QkInstance *inst, const void *buf, size_t len);

    /* a kernel with the flag QK_RATES: its operations. A table of an older size has none */
    const QkOperation *ops;
    uint32_t           nops;

    /* The library of the kernel (ADR 0029, decision 13): the types and the kinds that the kernel exports, as
     * Quadrilateral source. The source has the line `package NAME`, where NAME is the name of the kernel, so
     * content refers to a type as NAME.#Type. The compiler loads the library with the kernel: an author names
     * no file. NULL: the kernel exports nothing. A table of an older size has none */
    const char        *library;
} QkKernel;

/* The size of the table before it had operations: the host accepts a table of that size (ADR 0009 section 8) */
#define QK_SIZE_V1 offsetof(QkKernel, ops)
/* The size of the table before it had a library */
#define QK_SIZE_V2 offsetof(QkKernel, library)

/* Status codes of the host functions that return int */
enum { QK_HOST_OK = 0, QK_HOST_EMODE, QK_HOST_EROLE, QK_HOST_EINDEX, QK_HOST_EVALUE };

#endif
