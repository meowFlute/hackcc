/* Software floating point: FA = FA / FB. */
#include "hack_float.h"

#define SUB(k) \
	r = X.m[k]; \
	r -= Y.m[k] + carry; \
	carry = 0; \
	if ((int)r < 0) { \
		r &= LIMB; \
		carry = 1; \
	} \
	X.m[k] = r

/* X.m - Y.m as <0, 0 or >0 */
static int compare(void)
{
	int d = (int)X.m[4] - (int)Y.m[4];

	if (!d)
		d = (int)X.m[3] - (int)Y.m[3];
	if (!d)
		d = (int)X.m[2] - (int)Y.m[2];
	if (!d)
		d = (int)X.m[1] - (int)Y.m[1];
	return d;
}

void __hack_f64_div(void)
{
	static unsigned quotient[5];
	unsigned sign, q, r, carry;
	int i, bits, xz, yz;

	__hack_funpack(FA, &X);
	__hack_funpack(FB, &Y);
	X.sign = sign = (X.sign ^ Y.sign);
	xz = !(X.m[1] | X.m[2] | X.m[3] | X.m[4]);
	yz = !(Y.m[1] | Y.m[2] | Y.m[3] | Y.m[4]);
	if ((X.exp == FP_SPECIAL &&
	     (Y.exp == FP_SPECIAL ||
	      ((X.m[4] ^ LEAD) | X.m[1] | X.m[2] | X.m[3]))) ||
	    (Y.exp == FP_SPECIAL &&
	     ((Y.m[4] ^ LEAD) | Y.m[1] | Y.m[2] | Y.m[3])) ||
	    (xz && yz)) {
		__hack_fnan();
		return;
	}
	if (X.exp == FP_SPECIAL || yz) {
		__hack_finf(sign);
		return;
	}
	if (xz || Y.exp == FP_SPECIAL) {
		__hack_fzero(sign);
		return;
	}

	X.exp += 1023 - Y.exp;
	if (compare() < 0) {
		__hack_fdouble(X.m);
		--X.exp;
	}
	/* 59 quotient bits, the first of which is 1 */
	bits = 14;
	for (i = 4; i; --i) {
		q = 0;
		do {
			q += q;
			if (compare() >= 0) {
				carry = 0;
				SUB(1);
				SUB(2);
				SUB(3);
				X.m[4] -= Y.m[4] + carry;
				++q;
			}
			__hack_fdouble(X.m);
		} while (--bits);
		quotient[i] = q;
		bits = 15;
	}
	if (X.m[1] | X.m[2] | X.m[3] | X.m[4])
		quotient[1] |= 1;
	X.m[1] = quotient[1];
	X.m[2] = quotient[2];
	X.m[3] = quotient[3];
	X.m[4] = quotient[4];
	__hack_fpack();
}
