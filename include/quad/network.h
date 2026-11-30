#ifndef QUAD_NETWORK_H
#define QUAD_NETWORK_H

/* The propagator network (design section 8.3, docs/adr/0007 and 0008).
 *
 * A network has cells and propagators. A cell has a quantity type and two
 * interval values: its base, which is the committed state plus the schema
 * constraints, and its current value, which propagation narrows inside the
 * epoch. The real value of a quantity is always inside the cell's current
 * interval.
 *
 * Inside an epoch, everything is monotonic. qn_tell only narrows a cell, and a
 * propagator writes only through qn_tell. Propagation to a fixed point
 * therefore gives the same result in every order. The only non-monotonic
 * operations are qn_stage and qn_begin_epoch, and they are refused during
 * propagation.
 *
 * The agenda is first in, first out, and it starts in the order in which the
 * propagators were added, so a run that stops at its budget is reproducible.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "quad/decimal.h"
#include "quad/quantity.h"

typedef struct QNet QNet;
typedef uint32_t QnCell;

typedef enum {
    QN_OK = 0,
    QN_CONTRADICTION,   /* a cell's domain became empty */
    QN_BUDGET,          /* propagation stopped at its budget; qn_propagate continues it */
    QN_ETYPE,           /* the cells' quantity types do not fit the propagator */
    QN_ECELL,           /* no such cell */
    QN_EVALUE,          /* an invalid interval */
    QN_ESTAGED,         /* the cell already has a staged value for this boundary */
    QN_EPROPAGATING,    /* a non-monotonic call during propagation */
    QN_ENOMEM,
    QN_EGROUP,          /* no such group */
    QN_EDOMAIN,         /* an interval operation on a set cell, or the reverse */
} QnStatus;

const char *qn_status_str(QnStatus s);

QNet *qn_new(void);
void  qn_free(QNet *net);

/* --- building ------------------------------------------------------------ */

QnStatus qn_cell(QNet *net, const QType *type, QInterval base, QnCell *out);

/* Built-in propagators. Each one narrows every cell it names, in every
 * direction. `why`, if not NULL, gets the type error behind QN_ETYPE. */
QnStatus qn_sum(QNet *net, QnCell z, QnCell x, QnCell y, QStatus *why);         /* z = x + y */
QnStatus qn_difference(QNet *net, QnCell z, QnCell x, QnCell y, QStatus *why);  /* z = x - y */
QnStatus qn_product(QNet *net, QnCell z, QnCell x, QnCell y, QStatus *why);     /* z = x * y */
QnStatus qn_equal(QNet *net, QnCell a, QnCell b, QStatus *why);                 /* a = b */

/* a <= b, or a < b if `strict`. It lowers the upper bound of a and raises
 * the lower bound of b. In quanta, a < b removes one quantum. */
QnStatus qn_less_equal(QNet *net, QnCell a, QnCell b, bool strict, QStatus *why);

/* z = x / y, as x = z * y. Where y can be 0, this is weaker than division:
 * it also allows y = 0 with x = 0 and any z. */
QnStatus qn_quotient(QNet *net, QnCell z, QnCell x, QnCell y, QStatus *why);

/* A custom propagator. It reads with qn_get and writes only with qn_tell, so
 * it can only narrow. It runs again whenever one of `cells` narrows. */
typedef void (*QnFn)(QNet *net, void *ctx, const QnCell *cells, size_t n);
QnStatus qn_custom(QNet *net, const QnCell *cells, size_t n, QnFn fn, void *ctx);

/* A table propagator (ADR 0029): one function for many rows. Each row has
 * `nin` cells that the function reads and then `nout` cells that it tells:
 * `cells` has the rows one after the other. The function gets all rows in
 * one call. It reads with qn_get_dec or qn_get and tells with qn_tell_dec or
 * qn_tell. Its result for a row depends only on the cells that the row
 * reads, and it never narrows one of them. The function runs again when a
 * cell that a row reads narrows. An epoch in part starts the cells that a
 * row tells again only if a cell that the row reads started again. A cell is
 * an interval cell or a floating cell. */
QnStatus qn_table(QNet *net, const QnCell *cells, size_t nrows, size_t nin, size_t nout, QnFn fn, void *ctx);

/* A one-way propagator: z = x op y, or z = x for QN_COPY (then y is not
 * used). It computes z from x and y, and it never narrows x or y. It runs
 * again when x or y narrows. A quotient by an interval with 0 in it gives z no
 * bound. If the result does not meet the value of z, the propagator keeps z,
 * so it never makes a contradiction. The compiler uses it for a value that
 * the laws do not state, such as a gain of a stock (ADR 0025). */
typedef enum { QN_COPY, QN_ADD, QN_SUBTRACT, QN_MULTIPLY, QN_DIVIDE } QnArith;
QnStatus qn_compute(QNet *net, QnArith op, QnCell z, QnCell x, QnCell y, QStatus *why);

/* --- finite sets of atoms (ADR 0012) --------------------------------------------- */

/* A set cell holds the atoms of an enumeration kind that are still possible,
 * as a mask: atom i is bit i. Narrowing is a bitwise AND, and an empty mask is
 * a contradiction. A set cell has the same 16-byte storage as an interval
 * cell: qn_get and qn_base give the mask in `lo` and the universe in `hi`, so
 * code that only copies values works for both domains. */
#define QN_MAXATOMS 64

QnStatus qn_set_cell(QNet *net, uint32_t kind, unsigned natoms, uint64_t base, QnCell *out);
/* The 16-byte value of a set cell, as qn_get gives it */
QInterval qn_set_value(uint64_t mask, uint64_t universe);
bool     qn_is_set(const QNet *net, QnCell c);
uint64_t qn_get_set(const QNet *net, QnCell c);     /* 0 for an interval cell */
uint64_t qn_base_set(const QNet *net, QnCell c);
uint64_t qn_universe(const QNet *net, QnCell c);    /* 0 for an interval cell */
QnStatus qn_tell_set(QNet *net, QnCell c, uint64_t allowed);
QnStatus qn_stage_set(QNet *net, QnCell c, uint64_t mask);

/* a = b, for two set cells of the same kind */
QnStatus qn_set_equal(QNet *net, QnCell a, QnCell b);
/* x = table[a]: a is a set cell with n atoms, x an interval cell, and
 * table[i] is atom i's interval in x's scale. The network copies the table. */
QnStatus qn_element(QNet *net, QnCell x, QnCell a, const QInterval *table, size_t n);
/* b <=> (x in range): b is a boolean set cell (atom 0 false, atom 1 true) and
 * x an interval cell; range is in x's scale. */
QnStatus qn_reify_in(QNet *net, QnCell b, QnCell x, QInterval range);
/* b <=> (a in atoms): b is a boolean set cell and a a set cell; atoms is a
 * part of the universe of a, and not all of it. */
QnStatus qn_reify_set(QNet *net, QnCell b, QnCell a, uint64_t atoms);

/* Logic on boolean set cells (ADR 0022 section 2). A cell with the two atoms
 * is unknown. Each propagator works in each direction, and none changes an
 * unknown value into false:
 *   r <=> a && b: r is false if a or b is false, and true if the two are true.
 *   r <=> a || b: r is true if a or b is true, and false if the two are false.
 *   r <=> !a. */
QnStatus qn_and(QNet *net, QnCell r, QnCell a, QnCell b);
QnStatus qn_or(QNet *net, QnCell r, QnCell a, QnCell b);
QnStatus qn_not(QNet *net, QnCell r, QnCell a);

/* --- floating cells (ADR 0028) ------------------------------------------------------ */

/* A floating cell holds an interval of numbers of 18 digits, each bound with
 * its own exponent (quad/decimal.h). It is a derived cell: it takes no
 * stage, and each epoch starts it at its base. An inner value of a law has
 * no base: each epoch starts it with no bound, and the scale of its type has
 * no meaning. A derived field (ADR 0030) has the range of its types as its
 * base, and the scale of its kind: qn_get and qn_base give whole quanta of
 * that scale, rounded outward. The type gives the dimension and the kind for
 * the checks of a propagator.
 *
 * A propagator whose cells are all fixed computes as before. A propagator
 * with a floating cell takes each fixed cell as an exact number, quanta ×
 * 10^scale, and computes with numbers of 18 digits. A floating cell gets the
 * result as it is, and a fixed cell gets it rounded outward to its scale.
 * For a floating cell, a < b removes one unit of the 18th digit of the bound.
 * qn_reify_in takes a sign range for a floating cell: each finite bound is
 * -1, 0 or 1, where -1 is the largest number below 0 and 1 the smallest
 * number above 0. So `x < 0` is the range up to -1. qn_element does not take
 * a floating cell. A custom propagator reads and tells a floating cell with
 * qn_get and qn_tell, in whole quanta of the scale of its type. So it takes a
 * derived field, and not an inner value: the world refuses a kernel slot on
 * an inner value. */
QnStatus qn_float_cell(QNet *net, const QType *type, QnCell *out);
/* A floating cell with a base: `base` is in quanta of the scale of the type. A bound of 19 digits rounds outward. */
QnStatus qn_float_cell_in(QNet *net, const QType *type, QInterval base, QnCell *out);
bool     qn_is_float(const QNet *net, QnCell c);
/* The value of a cell as numbers of 18 digits: exact for a fixed cell (a
 * bound of 19 digits rounds outward). Top for a set cell. */
QDecIv   qn_get_dec(const QNet *net, QnCell c);
/* Narrows a floating cell to its meet with v, with no rounding. A fixed cell
 * gets v rounded outward to its scale. Otherwise as qn_tell. */
QnStatus qn_tell_dec(QNet *net, QnCell c, QDecIv v);

/* --- groups ------------------------------------------------------------------ */

/* A group of propagators can be disabled, for example the propagators of an
 * inactive model (ADR 0010). A disabled propagator never runs. Group 0 always
 * exists and is enabled. New propagators join the current group. */
typedef uint32_t QnGroup;

QnStatus qn_new_group(QNet *net, bool enabled, QnGroup *out);
void     qn_set_group(QNet *net, QnGroup g);   /* the group of new propagators */
/* Enabling a group puts its propagators on the agenda. Not monotonic, so it
 * is refused during propagation. */
QnStatus qn_group_enable(QNet *net, QnGroup g, bool enabled);
bool     qn_group_enabled(const QNet *net, QnGroup g);

/* --- the smallest and the largest of two values (ADR 0031 section 2) ---------- */

/* z = min(x, y) and z = max(x, y), for three quantities of one dimension.
 * Each computes with numbers of 18 digits, and a fixed cell gets its bound
 * rounded outward. Each works in each direction: z is between the smallest
 * and the largest bounds of x and y, x and y are not below z (min) or not
 * above z (max), and if one of the two cannot be z, the other is z. */
QnStatus qn_min(QNet *net, QnCell z, QnCell x, QnCell y, QStatus *why);
QnStatus qn_max(QNet *net, QnCell z, QnCell x, QnCell y, QStatus *why);

/* --- guards (ADR 0031) -------------------------------------------------------- */

/* A propagator with a guard runs only while its guard is true. The guard is
 * a boolean set cell. While the guard is false or unknown, the propagator
 * does nothing. The guard decides the propagator, and the propagator never
 * narrows the guard. This is monotonic: in an epoch a guard can become true,
 * and it cannot stop to be true. New propagators get the current guard.
 * QN_NO_GUARD: new propagators have no guard. */
#define QN_NO_GUARD UINT32_MAX
QnStatus qn_set_guard(QNet *net, QnCell guard);

/* --- inside an epoch (monotonic) ------------------------------------------ */

size_t       qn_ncells(const QNet *net);
/* For a floating cell: the value rounded outward to the scale of its type */
QInterval    qn_get(const QNet *net, QnCell c);
QInterval    qn_base(const QNet *net, QnCell c);
const QType *qn_type(const QNet *net, QnCell c);

/* Narrows the interval cell c to c ∩ v. QN_CONTRADICTION if the result is empty; then the cell
 * keeps its value, the network is contradicted until the next epoch, and
 * every later tell returns QN_CONTRADICTION. */
QnStatus qn_tell(QNet *net, QnCell c, QInterval v);

/* Runs the agenda until it is empty (QN_OK), a cell is empty
 * (QN_CONTRADICTION), or the budget is used (QN_BUDGET). */
QnStatus qn_propagate(QNet *net);

/* The number of propagator runs for each qn_propagate call. 0 means no limit,
 * the default. */
void     qn_set_budget(QNet *net, uint64_t runs);
uint64_t qn_runs(const QNet *net);   /* all propagator runs so far */
bool     qn_contradicted(const QNet *net, QnCell *where);
/* The propagator that ran when the contradiction came: its number in the
 * order in which the propagators were added, from 0. False if the network has
 * no contradiction, or if a tell outside a propagator made it. */
bool     qn_contradicted_by(const QNet *net, uint32_t *propagator);

/* --- epoch boundaries (non-monotonic) ------------------------------------- */

uint64_t qn_epoch(const QNet *net);
/* For the restore of a snapshot: applies the staged values, as
 * qn_begin_epoch does, and gives the new epoch the number `epoch`. */
QnStatus qn_restore_epoch(QNet *net, uint64_t epoch);
size_t   qn_group_count(const QNet *net);

/* Replaces the cell's base at the next boundary. A cell has one writer, so a
 * second stage of the same cell before the boundary is QN_ESTAGED. */
QnStatus qn_stage(QNet *net, QnCell c, QInterval v);

/* Applies the staged values, increments the epoch, sets every cell's current
 * value to its base, and puts every propagator on the agenda in order. The
 * caller then runs qn_propagate. */
QnStatus qn_begin_epoch(QNet *net);

#endif
