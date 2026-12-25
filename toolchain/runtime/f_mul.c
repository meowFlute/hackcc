/* Software floating point: FA = FA * FB. */
#include "hack_float.h"

static unsigned acc[5], t[5];

/* t[k] = 2 * t[k] + carry */
#define DOUBLE(k) \
	r = t[k]; \
	r += r + carry; \
	carry = 0; \
	if ((int)r < 0) { \
		r &= LIMB; \
		carry = 1; \
	} \
	t[k] = r

/* d += s + carry */
#define ADD(d, s) \
	r = d; \
	r += s + carry; \
	carry = 0; \
	if ((int)r < 0) { \
		r &= LIMB; \
		carry = 1; \
	} \
	d = r

/* acc += X.m * limb, where 0 < limb < 2^15 */
static void mul_limb(unsigned limb)
{
	unsigned r, carry;
	int bits = 15;

	while (!(limb & 0x4000U)) {
		limb += limb;
		--bits;
	}
	t[0] = t[1] = t[2] = t[3] = t[4] = 0;
	do {
		carry = 0;
		DOUBLE(0);
		DOUBLE(1);
		DOUBLE(2);
		DOUBLE(3);
		t[4] += t[4] + carry;
		if (limb & 0x4000U) {
			carry = 0;
			ADD(t[0], X.m[1]);
			ADD(t[1], X.m[2]);
			ADD(t[2], X.m[3]);
			ADD(t[3], X.m[4]);
			t[4] += carry;
		}
		limb += limb;
	} while (--bits);
	carry = 0;
	ADD(acc[0], t[0]);
	ADD(acc[1], t[1]);
	ADD(acc[2], t[2]);
	ADD(acc[3], t[3]);
	acc[4] += t[4] + carry;
}

void __hack_f64_mul(void)
{
	unsigned lost, sign;
	int i, xz, yz;

	__hack_funpack(FA, &X);
	__hack_funpack(FB, &Y);
	X.sign = sign = (X.sign ^ Y.sign);
	xz = !(X.m[1] | X.m[2] | X.m[3] | X.m[4]);
	yz = !(Y.m[1] | Y.m[2] | Y.m[3] | Y.m[4]);
	if (X.exp == FP_SPECIAL || Y.exp == FP_SPECIAL) {
		if (xz || yz ||
		    (X.exp == FP_SPECIAL &&
		     ((X.m[4] ^ LEAD) | X.m[1] | X.m[2] | X.m[3])) ||
		    (Y.exp == FP_SPECIAL &&
		     ((Y.m[4] ^ LEAD) | Y.m[1] | Y.m[2] | Y.m[3])))
			__hack_fnan();
		else
			__hack_finf(sign);
		return;
	}
	if (xz || yz) {
		__hack_fzero(sign);
		return;
	}

	/* acc = X.m * Y.m >> 45 */
	acc[0] = acc[1] = acc[2] = acc[3] = acc[4] = 0;
	lost = 0;
	for (i = 1; i <= 4; ++i) {
		lost |= acc[0];
		acc[0] = acc[1];
		acc[1] = acc[2];
		acc[2] = acc[3];
		acc[3] = acc[4];
		acc[4] = 0;
		if (Y.m[i])
			mul_limb(Y.m[i]);
	}
	X.exp += Y.exp - 1021;
	/* The leading one is at bit 71 or 72; it belongs at 73. */
	do {
		if ((int)(acc[0] += acc[0]) < 0) {
			acc[0] &= LIMB;
			__hack_fdouble(acc);
			acc[1] |= 1;
		} else {
			__hack_fdouble(acc);
		}
		--X.exp;
	} while (!(acc[4] & LEAD));
	X.m[1] = acc[1];
	X.m[2] = acc[2];
	X.m[3] = acc[3];
	X.m[4] = acc[4];
	if (lost | acc[0])
		X.m[1] |= 1;
	__hack_fpack();
}
