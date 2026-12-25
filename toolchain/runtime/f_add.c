/* Software floating point: FA = FA + FB. */
#include "hack_float.h"

void __hack_f64_add(void)
{
	struct __hack_unpacked *big = &X, *small = &Y, *t;
	unsigned r, carry;
	unsigned *p, *q;
	int i, d, xz, yz;

	__hack_funpack(FA, &X);
	__hack_funpack(FB, &Y);
	xz = !(X.m[1] | X.m[2] | X.m[3] | X.m[4]);
	yz = !(Y.m[1] | Y.m[2] | Y.m[3] | Y.m[4]);
	if (X.exp == FP_SPECIAL || Y.exp == FP_SPECIAL) {
		if ((X.exp == FP_SPECIAL && X.m[4] != LEAD) ||
		    (Y.exp == FP_SPECIAL && Y.m[4] != LEAD) ||
		    (X.exp == FP_SPECIAL && (X.m[1] | X.m[2] | X.m[3])) ||
		    (Y.exp == FP_SPECIAL && (Y.m[1] | Y.m[2] | Y.m[3])) ||
		    (X.exp == Y.exp && X.sign != Y.sign))
			__hack_fnan();
		else
			__hack_finf(X.exp == FP_SPECIAL ? X.sign : Y.sign);
		return;
	}
	if (yz) {
		if (xz)
			__hack_fzero(X.sign & Y.sign);
		return;		/* FA + 0 */
	}
	if (xz) {
		FA[0] = FB[0];
		FA[1] = FB[1];
		FA[2] = FB[2];
		FA[3] = FB[3];
		return;
	}

	d = X.exp - Y.exp;
	if (!d)
		for (i = 4; i && !d; --i)
			d = (int)X.m[i] - (int)Y.m[i];
	if (d < 0) {
		t = big;
		big = small;
		small = t;
	}
	d = big->exp - small->exp;
	if (d && __hack_fshift(small->m, d))
		small->m[1] |= 1;
	p = big->m;
	q = small->m;
	carry = 0;
	if (X.sign == Y.sign) {
		for (i = 1; i <= 4; ++i) {
			r = *++p + *++q + carry;
			carry = 0;
			if (i < 4 && (int)r < 0) {
				r &= LIMB;
				carry = 1;
			}
			X.m[i] = r;
		}
		X.exp = big->exp;
		if (X.m[4] & 0x4000U) {
			if (__hack_fshift(X.m, 1))
				X.m[1] |= 1;
			++X.exp;
		}
	} else {
		for (i = 1; i <= 4; ++i) {
			r = *++p - *++q - carry;
			carry = 0;
			if ((int)r < 0) {
				r &= LIMB;
				carry = 1;
			}
			X.m[i] = r;
		}
		if (!(X.m[1] | X.m[2] | X.m[3] | X.m[4])) {
			__hack_fzero(0);
			return;
		}
		X.sign = big->sign;
		X.exp = big->exp;
		__hack_fnormalize();
	}
	__hack_fpack();
}
