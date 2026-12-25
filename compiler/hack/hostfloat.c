/*
 * Arithmetic on floating constants, with the host's double.
 *
 * The target has IEEE binary32 and binary64 and so has every likely host. PCC's
 * own soft_*() work with the target's long double, which here has no more bits
 * than double, and they then do not always round correctly. The result of one
 * operation on floats in double, rounded to float, is the correct one.
 */
#include "pass1.h"
#include <float.h>
#include <math.h>

#if DBL_MANT_DIG != 53 || DBL_MAX_EXP != 1024 || FLT_MANT_DIG != 24 || \
    FLT_EVAL_METHOD != 0
#error "constants need a host with IEEE float and double"
#endif

static double
get(SFP p)
{
	uint64_t w = (uint64_t)p->fp[1] << 32 | p->fp[0];
	double d;

	memcpy(&d, &w, sizeof d);
	return d;
}

static void
put(SFP p, double d)
{
	uint64_t w;

	if (isnan(d)) {
		soft_nan(p, "");
		return;
	}
	memcpy(&w, &d, sizeof d);
	p->fp[0] = (uint32_t)w;
	p->fp[1] = (uint32_t)(w >> 32);
}

/* The value of a constant in the source; rounded once, to its own type. */
void
strtosf(SFP p, char *str, TWORD t)
{
	put(p, t == FLOAT ? strtof(str, NULL) : strtod(str, NULL));
}

/* The bits of p in type t, as 32-bit words, the low one first. */
uint32_t *
soft_toush(SFP p, TWORD t, int *nbits)
{
	static uint32_t w[2];
	float f;

	*nbits = t == FLOAT ? 32 : 64;
	w[0] = p->fp[0];
	w[1] = p->fp[1];
	if (t == FLOAT) {
		f = (float)get(p);
		memcpy(w, &f, sizeof f);
	}
	return w;
}

void
soft_fp2fp(SFP p, TWORD t)
{
	if (t == FLOAT)
		put(p, (float)get(p));
}

void
soft_int2fp(SFP p, CONSZ l, TWORD from, TWORD t)
{
	if (t == FLOAT)
		put(p, ISUNSIGNED(from) ? (float)(U_CONSZ)l : (float)l);
	else
		put(p, ISUNSIGNED(from) ? (double)(U_CONSZ)l : (double)l);
}

/* A value out of range, which is undefined, becomes the nearest one. */
CONSZ
soft_fp2int(SFP p, TWORD t)
{
	static const CONSZ min[] = { MIN_CHAR, 0, MIN_SHORT, 0, MIN_INT, 0,
	    MIN_LONG, 0, MIN_LONGLONG, 0 };
	static const U_CONSZ max[] = { MAX_CHAR, MAX_UCHAR, MAX_SHORT,
	    MAX_USHORT, MAX_INT, MAX_UNSIGNED, MAX_LONG, MAX_ULONG,
	    MAX_LONGLONG, MAX_ULONGLONG };
	double d = get(p);

	if (isnan(d))
		return 0;
	if (d <= (double)min[t - CHAR])
		return min[t - CHAR];
	if (d >= (double)max[t - CHAR])
		return (CONSZ)max[t - CHAR];
	return d < 0 ? (CONSZ)d : (CONSZ)(U_CONSZ)d;
}

void soft_neg(SFP p) { p->fp[1] ^= 0x80000000; }
void soft_plus(SFP a, SFP b, TWORD t) { put(a, get(a) + get(b)); }
void soft_minus(SFP a, SFP b, TWORD t) { put(a, get(a) - get(b)); }
void soft_mul(SFP a, SFP b, TWORD t) { put(a, get(a) * get(b)); }
void soft_div(SFP a, SFP b, TWORD t) { put(a, get(a) / get(b)); }

int
soft_cmp(SFP a, SFP b, int o)
{
	double x = get(a), y = get(b);

	switch (o) {
	case GT: return x > y;
	case LT: return x < y;
	case GE: return x >= y;
	case LE: return x <= y;
	case EQ: return x == y;
	default: return x != y;
	}
}
