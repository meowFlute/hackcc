/* Software floating point: unpacking, normalizing and rounding. */
#include "hack_float.h"

struct __hack_unpacked __hack_fx, __hack_fy;

void __hack_fzero(unsigned sign)
{
	FA[0] = FA[1] = FA[2] = 0;
	FA[3] = sign;
}

void __hack_finf(unsigned sign)
{
	FA[0] = FA[1] = FA[2] = 0;
	FA[3] = sign | 0x7ff0U;
}

void __hack_fnan(void)
{
	FA[0] = FA[1] = FA[2] = 0;
	FA[3] = 0x7ff8U;
}

void __hack_fdouble(unsigned *m)
{
	unsigned r, carry = 0;
	int i = 4;

	do {
		++m;
		r = *m;
		r += r + carry;
		carry = 0;
		if ((int)r < 0) {
			r &= LIMB;
			carry = 1;
		}
		*m = r;
	} while (--i);
	m[1] += m[1] + carry;
}

unsigned __hack_fshift(unsigned *m, int n)
{
	unsigned lost = 0;

	if (n > 60)
		n = 60;
	while (n >= 15) {
		lost |= m[1];
		m[1] = m[2];
		m[2] = m[3];
		m[3] = m[4];
		m[4] = 0;
		n -= 15;
	}
	if (n) {
		/* >> n is << (15 - n), then down one limb */
		m[5] = 0;
		for (n = 15 - n; n; --n)
			__hack_fdouble(m);
		lost |= m[1];
		m[1] = m[2];
		m[2] = m[3];
		m[3] = m[4];
		m[4] = m[5];
	}
	return lost;
}

void __hack_fnormalize(void)
{
	while (!X.m[4] && !(X.m[3] & 0x4000U)) {
		X.m[4] = X.m[3];
		X.m[3] = X.m[2];
		X.m[2] = X.m[1];
		X.m[1] = 0;
		X.exp -= 15;
	}
	while (!(X.m[4] & LEAD)) {
		__hack_fdouble(X.m);
		--X.exp;
	}
}

void __hack_funpack(const unsigned *w, struct __hack_unpacked *u)
{
	unsigned w0 = w[0], w1 = w[1], w2 = w[2], top = w[3];
	unsigned hi = top & 15;

	u->sign = top & 0x8000U;
	u->exp = (top & 0x7ff0U) >> 4;
	if (u->exp)
		hi |= 16;
	else
		u->exp = 1;
	u->m[1] = (w0 << 6) & LIMB;
	u->m[2] = w0 >> 9 | ((w1 << 7) & LIMB);
	u->m[3] = w1 >> 8 | ((w2 << 8) & LIMB);
	u->m[4] = w2 >> 7 | hi << 9;
	if (!(hi & 16) && (u->m[1] | u->m[2] | u->m[3] | u->m[4]))
		while (!(u->m[4] & LEAD)) {
			__hack_fdouble(u->m);
			--u->exp;
		}
}

void __hack_fpack(void)
{
	unsigned rest, m1, m2, m3, m4;
	int e = X.exp;

	if (e >= FP_SPECIAL) {
		__hack_finf(X.sign);
		return;
	}
	if (e <= 0) {
		if (__hack_fshift(X.m, 1 - e))
			X.m[1] |= 1;
		e = 1;
	}
	m1 = X.m[1];
	m2 = X.m[2];
	m3 = X.m[3];
	m4 = X.m[4];
	rest = m1 & 63;
	if (rest > 32 || (rest == 32 && (m1 & 64))) {
		m1 += 64;
		if ((int)m1 < 0) {
			m1 &= LIMB;
			if ((int)++m2 < 0) {
				m2 = 0;
				if ((int)++m3 < 0) {
					m3 = 0;
					++m4;
				}
			}
		}
	}
	FA[0] = m1 >> 6 | m2 << 9;
	FA[1] = m2 >> 7 | m3 << 8;
	FA[2] = m3 >> 8 | m4 << 7;
	/* The leading one, if any, increments the exponent field. */
	FA[3] = X.sign | ((unsigned)(e - 1) << 4) + (m4 >> 9);
}
