/* 64-bit integers: division. It truncates; dividing by 0 has no useful result. */
#include "hack_float.h"

static unsigned r[4];		/* the remainder */

static void negate(unsigned *w)
{
	int k = 4;

	while (!(*w = -*w) && --k)
		w++;
	while (--k > 0) {
		++w;
		*w = ~*w;
	}
}

/* FA = FA / FB, r = FA % FB */
static void divide(void)
{
	int words = 4, bits, k;
	unsigned x, y, borrow;

	r[0] = r[1] = r[2] = r[3] = 0;
	/* Whole words of zeros at the top need no work. */
	while (words && !FA[3]) {
		FA[3] = FA[2];
		FA[2] = FA[1];
		FA[1] = FA[0];
		FA[0] = 0;
		--words;
	}
	bits = words * 16;
	if (!(FB[1] | FB[2] | FB[3] | (FB[0] & 0x8000U))) {
		/* The remainder has one word. */
		x = 0;
		y = FB[0];
		for (; bits; --bits) {
			x += x;
			if ((int)FA[3] < 0)
				++x;
			FA[3] += FA[3];
			if ((int)FA[2] < 0)
				++FA[3];
			FA[2] += FA[2];
			if ((int)FA[1] < 0)
				++FA[2];
			FA[1] += FA[1];
			if ((int)FA[0] < 0)
				++FA[1];
			FA[0] += FA[0];
			if (x >= y) {
				x -= y;
				++FA[0];
			}
		}
		r[0] = x;
		return;
	}
	for (; bits; --bits) {
		/* r:FA *= 2 */
		borrow = r[3] & 0x8000U;	/* a bit 64 of r */
		r[3] += r[3] + ((int)r[2] < 0);
		r[2] += r[2] + ((int)r[1] < 0);
		r[1] += r[1] + ((int)r[0] < 0);
		r[0] += r[0] + ((int)FA[3] < 0);
		FA[3] += FA[3] + ((int)FA[2] < 0);
		FA[2] += FA[2] + ((int)FA[1] < 0);
		FA[1] += FA[1] + ((int)FA[0] < 0);
		FA[0] += FA[0];
		if (!borrow) {
			for (k = 3; k && r[k] == FB[k]; --k)
				;
			if (r[k] < FB[k])
				continue;
		}
		borrow = 0;
		for (k = 0; k < 4; k++) {
			x = r[k];
			y = FB[k] + borrow;
			if (y || !borrow) {
				borrow = x < y;
				r[k] = x - y;
			}
		}
		++FA[0];
	}
}

static void take_remainder(void)
{
	FA[0] = r[0];
	FA[1] = r[1];
	FA[2] = r[2];
	FA[3] = r[3];
}

void __hack_i64_divu(void)
{
	divide();
}

void __hack_i64_modu(void)
{
	divide();
	take_remainder();
}

/* Divide the magnitudes; returns the signs. */
static int magnitudes(void)
{
	int signs = 0;

	if ((int)FA[3] < 0) {
		negate(FA);
		signs = 3;	/* of the remainder, and the quotient */
	}
	if ((int)FB[3] < 0) {
		negate(FB);
		signs ^= 1;
	}
	divide();
	return signs;
}

void __hack_i64_divs(void)
{
	if (magnitudes() & 1)
		negate(FA);
}

void __hack_i64_mods(void)
{
	int signs = magnitudes();

	take_remainder();
	if (signs & 2)
		negate(FA);
}
