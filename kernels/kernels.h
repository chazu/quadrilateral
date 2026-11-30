#ifndef QUAD_STANDARD_KERNELS_H
#define QUAD_STANDARD_KERNELS_H

/* The standard set of kernels (ADR 0029): one kernel for each domain of
 * physics. A kernel has operations, and an operation computes the law of a
 * type that the kernel exports (kernels/NAME.quad). This library is not a part of
 * libquad.a: a program that uses the standard library gives the kernels to
 * qi_compile and to qi_instantiate, in QiOptions.
 *
 * Each kernel computes with ranges of numbers of 18 digits and with whole
 * numbers only, so its results are the same on each platform. */

#include <stddef.h>

#include "quad/kernel.h"

/* heat: the transfer of heat.
 *
 * conduction, for the type heat.#Conduction of kernels/heat.quad. It computes the law
 * `flow`: power == conductance * (hot.temperature - cold.temperature).
 *   in   hot.temperature, cold.temperature   K
 *   in   conductance                         W/K
 *   out  power                               W
 *
 * storage, for the type #HeatStore. It computes the law `storage` in the
 * direction of a run: energy == capacity * temperature, for the temperature.
 *   in   energy                              J
 *   in   capacity                            J/K
 *   out  temperature                         K */
const QkKernel *qk_heat(void);

/* Each kernel of the standard set */
const QkKernel *const *qk_standard(size_t *n);

#endif
