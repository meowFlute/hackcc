/*
 * Private interface of the software floating-point library.
 *
 * The compiler loads operands into __hack_v_fa and __hack_v_fb (binary64, low
 * word first), calls a stub in hack_rt.s and finds the result in __hack_v_fa.
 * binary32 is widened first and narrowed afterwards; binary64 has enough
 * precision to make that equal to rounding + - * / once.
 *
 * Unpacked mantissas use 15-bit limbs: the carry of an addition is then the
 * sign bit, which is the cheapest thing to test on this CPU. m[1] is the low
 * limb and m[4] the high one. Normalized, the leading one is bit 13 of m[4]
 * (bit 58 of the mantissa), so the 53 result bits end at bit 6.
 * m[0] and m[5] are scratch.
 */
#ifndef HACK_FLOAT_H
#define HACK_FLOAT_H

#define LIMB 0x7fffU
#define LEAD 0x2000U

struct __hack_unpacked {
	unsigned sign;		/* 0 or 0x8000 */
	int exp;		/* biased; FP_SPECIAL for infinity and NaN */
	unsigned m[6];		/* all zero for zero */
};

#define FP_SPECIAL 2047

extern unsigned __hack_v_fa[4], __hack_v_fb[4];
extern struct __hack_unpacked __hack_fx, __hack_fy;

#define FA __hack_v_fa
#define FB __hack_v_fb
#define X __hack_fx
#define Y __hack_fy

void __hack_funpack(const unsigned *w, struct __hack_unpacked *u);
void __hack_fpack(void);	/* round and store X in FA */
void __hack_fnormalize(void);	/* X; must not be zero */
void __hack_fdouble(unsigned *m);	/* m[1..4] *= 2 */
/* m[1..4] >>= n; nonzero if any one bits were lost */
unsigned __hack_fshift(unsigned *m, int n);
void __hack_fnan(void);		/* FA = NaN */
void __hack_finf(unsigned sign);	/* FA = infinity */
void __hack_fzero(unsigned sign);	/* FA = 0 */

#endif
