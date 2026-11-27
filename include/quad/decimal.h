#ifndef QUAD_DECIMAL_H
#define QUAD_DECIMAL_H

/* Numbers of 18 digits with a decimal exponent, and intervals of them
 * (docs/adr/0028 sections 2 and 3). A floating cell of the network holds
 * such an interval.
 *
 * A number is m × 10^e. m is a whole number of exactly 18 digits
 * (10^17 <= |m| < 10^18), or 0 for zero with e = 0. So one value has one
 * form. This is the form of QgNum of the stepper (src/group.h).
 *
 * The exponent has a fixed range: QD_EMIN <= e <= QD_EMAX. That is the
 * range of 16 bits. It is far outside each value of a world, and two
 * exponents of a product still fit an int32. A result outside the range
 * rounds outward: a magnitude that is too small becomes 0 or the smallest
 * number of the range on the outward side, and a magnitude that is too
 * large becomes no bound (or the largest number, for a bound on the inward
 * side). So each result stays sound.
 *
 * An interval bound can be infinite: m == Q_NINF for no lower bound, and
 * m == Q_INF for no upper bound, with e = 0.
 *
 * Each operation computes the exact result in __int128 and rounds each
 * bound outward to 18 digits: a lower bound down, an upper bound up. The
 * result contains each exact answer (ADR 0001). The arithmetic uses whole
 * numbers only, so each platform gives the same bits (ADR 0004). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "quad/quantity.h"

typedef struct { int64_t m; int32_t e; } QDec;
typedef struct { QDec lo, hi; } QDecIv;

#define QD_DIGITS 18
#define QD_EMIN   (-32768)
#define QD_EMAX   32767

QDec   qd_zero(void);
QDec   qd_ninf(void);
QDec   qd_inf(void);
bool   qd_is_inf(QDec a);              /* either infinity */
bool   qd_valid(QDec a);               /* a normal form, or an infinity */
int    qd_cmp(QDec a, QDec b);         /* -1, 0 or 1; the infinities compare as well */
int    qd_sign(QDec a);

/* The number v × 10^e, rounded down (dir < 0), up (dir > 0), or exact
 * where it fits: dir == 0 rounds toward zero. */
QDec   qd_make(int64_t v, int e, int dir);
/* The largest number below a, and the smallest number above a: one unit of
 * the 18th digit (ADR 0028 section 5). An infinity stays. */
QDec   qd_next_down(QDec a);
QDec   qd_next_up(QDec a);

QDecIv qd_top(void);
QDecIv qd_point(QDec a);
bool   qd_iv_valid(QDecIv a);
bool   qd_iv_eq(QDecIv a, QDecIv b);
/* The meet takes the larger lower bound and the smaller upper bound, and it
 * does not round. False if the result is empty. */
bool   qd_meet(QDecIv a, QDecIv b, QDecIv *out);

QDecIv qd_add(QDecIv a, QDecIv b);
QDecIv qd_sub(QDecIv a, QDecIv b);
QDecIv qd_neg(QDecIv a);
QDecIv qd_mul(QDecIv a, QDecIv b);
QDecIv qd_div(QDecIv a, QDecIv b);     /* b with 0 in it gives top */

/* The border with a cell of a fixed scale (ADR 0028 section 4). A fixed
 * value is quanta × 10^scale. A bound of 19 digits rounds outward by one
 * digit. A conversion to quanta rounds outward to the scale. A bound out
 * of the finite range of quanta becomes no bound, or Q_FMAX and Q_FMIN on
 * the inward side, as qi_conv does. */
QDecIv    qd_of_fixed(QInterval v, int scale);
QInterval qd_to_fixed(QDecIv v, int scale);

/* Text: 1.5e-17, 250, 0.001. A bound in the shortest form with all of its
 * digits. Returns the length of the full text, as snprintf does. */
size_t qd_format(QDec a, char *buf, size_t len);
/* An interval as text, in the form of qi_format_interval: unknown, 2.5,
 * >= 0, <= 5, 2.5 .. 3. */
void   qd_format_interval(QDecIv v, char *buf, size_t len);

#endif
