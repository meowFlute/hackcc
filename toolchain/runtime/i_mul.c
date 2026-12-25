/* 64-bit integers: FA = FA * FB, modulo 2^64. */
#include "hack_float.h"

static unsigned a[4];

/* FA[k] += s + carry, where `carry` is set for the next word */
#define ADD(k, s) \
	x = s; \
	x += carry; \
	if (x) { \
		FA[k] += x; \
		carry = FA[k] < x; \
	}

void __hack_i64_mul(void)
{
	unsigned w, x, carry;
	int k, bits, started = 0;

	for (k = 0; k < 4; k++) {
		a[k] = FA[k];
		FA[k] = 0;
	}
	for (k = 3; k >= 0; k--) {
		w = FB[k];
		if (!started) {
			if (!w)
				continue;
			started = 1;
		}
		for (bits = 16; bits; bits--) {
			carry = (int)FA[2] < 0;
			FA[3] += FA[3] + carry;
			carry = (int)FA[1] < 0;
			FA[2] += FA[2] + carry;
			carry = (int)FA[0] < 0;
			FA[1] += FA[1] + carry;
			FA[0] += FA[0];
			if ((int)w < 0) {
				carry = 0;
				ADD(0, a[0])
				ADD(1, a[1])
				ADD(2, a[2])
				FA[3] += a[3] + carry;
			}
			w += w;
		}
	}
}
