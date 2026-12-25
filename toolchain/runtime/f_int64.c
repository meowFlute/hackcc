/* Software floating point: conversion from and to 64-bit integers. */
#include "hack_float.h"

static void negate(void)
{
	FA[1] = ~FA[1];
	FA[2] = ~FA[2];
	FA[3] = ~FA[3];
	if (!(FA[0] = -FA[0]) && !++FA[1] && !++FA[2])
		++FA[3];
}

/* FA = FA, an unsigned integer, with the given sign */
static void from_magnitude(unsigned sign)
{
	unsigned lost = 0;
	int exp = 1023 + 58;

	if (!(FA[0] | FA[1] | FA[2] | FA[3])) {
		__hack_fzero(0);
		return;
	}
	/* The mantissa has 59 bits: collect in bit 0 what does not fit. */
	while (FA[3] >= 0x800U) {
		lost |= FA[0] & 1;
		FA[0] = FA[0] >> 1 | FA[1] << 15;
		FA[1] = FA[1] >> 1 | FA[2] << 15;
		FA[2] = FA[2] >> 1 | FA[3] << 15;
		FA[3] >>= 1;
		++exp;
	}
	X.sign = sign;
	X.exp = exp;
	X.m[1] = (FA[0] & LIMB) | lost;
	X.m[2] = FA[0] >> 15 | (FA[1] << 1 & LIMB);
	X.m[3] = FA[1] >> 14 | (FA[2] << 2 & LIMB);
	X.m[4] = FA[2] >> 13 | FA[3] << 3;
	__hack_fnormalize();
	__hack_fpack();
}

void __hack_f64_from_u64(void)
{
	from_magnitude(0);
}

void __hack_f64_from_s64(void)
{
	unsigned sign = FA[3] & 0x8000U;

	if (sign)
		negate();
	from_magnitude(sign);
}

/*
 * FA = FA, truncated. Out-of-range values, for which C defines no result, give
 * the low 64 bits; infinities and NaNs give 0.
 */
void __hack_f64_to_64(void)
{
	int n;

	__hack_funpack(FA, &X);
	n = 1023 + 58 - X.exp;
	FA[0] = FA[1] = FA[2] = FA[3] = 0;
	if (n >= 59 || n <= -64)
		return;
	if (n > 0)
		__hack_fshift(X.m, n);
	FA[0] = X.m[1] | X.m[2] << 15;
	FA[1] = X.m[2] >> 1 | X.m[3] << 14;
	FA[2] = X.m[3] >> 2 | X.m[4] << 13;
	FA[3] = X.m[4] >> 3;
	for (; n < 0; ++n) {
		FA[3] += FA[3] + ((int)FA[2] < 0);
		FA[2] += FA[2] + ((int)FA[1] < 0);
		FA[1] += FA[1] + ((int)FA[0] < 0);
		FA[0] += FA[0];
	}
	if (X.sign)
		negate();
}

/*
 * Before a conversion to float: a value that double would round gets a one
 * below what matters for float, so that it is rounded only once.
 */
void __hack_i64_sticky(void)
{
	if (FA[3] + 32U >= 64U && (FA[0] & 0x7ffU))
		FA[0] = (FA[0] & 0xf800U) | 0x800U;
}
