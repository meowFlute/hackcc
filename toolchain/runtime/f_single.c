/* Software floating point: binary32 <-> binary64. */
#include "hack_float.h"

static void widen(unsigned *w)
{
	unsigned lo = w[0], hi = w[1], sign = hi & 0x8000U;
	int bias = 896 << 4;

	hi &= 0x7fffU;
	w[0] = 0;
	if (hi >= 0x7f80U) {
		w[1] = 0;
		w[2] = 0;
		w[3] = hi != 0x7f80U || lo ? 0x7ff8U : sign | 0x7ff0U;
		return;
	}
	if (hi < 0x80U) {
		if (!(lo | hi)) {
			w[1] = 0;
			w[2] = 0;
			w[3] = sign;
			return;
		}
		/* The leading one ends up adding 1 to the exponent field. */
		do {
			hi += hi;
			if ((int)lo < 0)
				++hi;
			lo += lo;
			bias -= 16;
		} while (hi < 0x80U);
	}
	w[1] = lo << 13;
	w[2] = lo >> 3 | hi << 13;
	w[3] = sign | (hi >> 3) + bias;
}

void __hack_f32_widen_a(void)
{
	widen(FA);
}

void __hack_f32_widen_b(void)
{
	widen(FB);
}

/* FA[0..1] = FA rounded to binary32 */
void __hack_f32_narrow(void)
{
	unsigned rest, m3, m4;
	int e;

	__hack_funpack(FA, &X);
	if (X.exp == FP_SPECIAL) {
		FA[0] = 0;
		if ((X.m[4] ^ LEAD) | X.m[1] | X.m[2] | X.m[3])
			FA[1] = 0x7fc0U;
		else
			FA[1] = X.sign | 0x7f80U;
		return;
	}
	e = X.exp - 896;
	if (e >= 255) {
		FA[0] = 0;
		FA[1] = X.sign | 0x7f80U;
		return;
	}
	if (e <= 0) {
		if (__hack_fshift(X.m, 1 - e))
			X.m[1] |= 1;
		e = 1;
	}
	m3 = X.m[3];
	m4 = X.m[4];
	rest = m3 & 31;
	if (rest > 16 ||
	    (rest == 16 && ((m3 & 32) | X.m[1] | X.m[2]))) {
		m3 += 32;
		if ((int)m3 < 0) {
			m3 &= LIMB;
			++m4;
		}
	}
	FA[0] = m3 >> 5 | m4 << 10;
	FA[1] = X.sign | ((unsigned)(e - 1) << 7) + (m4 >> 6);
}
