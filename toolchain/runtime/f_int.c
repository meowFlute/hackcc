/* Software floating point: conversion from and to 32-bit integers. */
#include "hack_float.h"

/* FA = FA[0..1], unsigned, with the given sign */
static void from_magnitude(unsigned sign)
{
	unsigned lo = FA[0], hi = FA[1];

	if (!(lo | hi)) {
		__hack_fzero(0);
		return;
	}
	X.sign = sign;
	X.exp = 1023 + 58 - 15;
	X.m[1] = 0;
	X.m[2] = lo & LIMB;
	X.m[3] = (hi + hi) & LIMB;
	if ((int)lo < 0)
		++X.m[3];
	X.m[4] = hi >> 14;
	__hack_fnormalize();
	__hack_fpack();
}

void __hack_f64_from_u32(void)
{
	from_magnitude(0);
}

void __hack_f64_from_s32(void)
{
	unsigned sign = FA[1] & 0x8000U;

	if (sign) {
		FA[1] = ~FA[1];
		FA[0] = -FA[0];
		if (!FA[0])
			++FA[1];
	}
	from_magnitude(sign);
}

/*
 * FA[0..1] = FA, truncated. Out-of-range values, for which C defines no
 * result, give the low 32 bits; infinities and NaNs give 0.
 */
void __hack_f64_to_32(void)
{
	unsigned lo, hi;
	int n;

	__hack_funpack(FA, &X);
	n = 1023 + 58 - X.exp;
	lo = hi = 0;
	if (n < 59 && n > -32) {
		if (n > 0)
			__hack_fshift(X.m, n);
		else
			for (; n; ++n) {
				X.m[4] &= LIMB >> 1;
				__hack_fdouble(X.m);
			}
		lo = X.m[1] | X.m[2] << 15;
		hi = X.m[2] >> 1 | X.m[3] << 14;
		if (X.sign) {
			hi = ~hi;
			lo = -lo;
			if (!lo)
				++hi;
		}
	}
	FA[0] = lo;
	FA[1] = hi;
}
