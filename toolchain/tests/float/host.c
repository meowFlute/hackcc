/*
 * host ROM SEED BATCHES: run target.c on random operand pairs in the emulator
 * and compare each result with the host's IEEE hardware, bit for bit.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hack.h"

#define N 150
#define IN 8000
#define OUT (IN + 8 * N)
#define OUT_WORDS 33

static uint64_t state;
static Hack *hack;
static uint16_t expected[N * OUT_WORDS], *next;

static uint64_t rnd(void)
{
	uint64_t z = (state += 0x9e3779b97f4a7c15u);

	z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9u;
	z = (z ^ z >> 27) * 0x94d049bb133111ebu;
	return z ^ z >> 31;
}

static void words(uint16_t **to, uint64_t v, int n)
{
	while (n--) {
		*(*to)++ = (uint16_t)v;
		v >>= 16;
	}
}

static void putd(volatile double d)
{
	uint64_t v;

	memcpy(&v, (void *)&d, 8);
	words(&next, isnan(d) ? 0x7ff8000000000000u : v, 4);
}

static void putf(volatile float d)
{
	uint32_t v;

	memcpy(&v, (void *)&d, 4);
	words(&next, isnan(d) ? 0x7fc00000u : v, 2);
}

/* A mantissa with long runs of zeros or ones finds more rounding cases. */
static uint64_t mantissa(int bits)
{
	uint64_t m = rnd();

	switch (rnd() % 6) {
	case 0: m = 0; break;
	case 1: m = ~0ull; break;
	case 2: m = 1ull << rnd() % bits; break;
	case 3: m = ~0ull << rnd() % bits; break;
	case 4: m = (rnd() & rnd() & rnd()) ; break;
	}
	return m & ((1ull << bits) - 1);
}

static uint64_t pattern64(uint64_t near)
{
	uint64_t e;

	switch (rnd() % 10) {
	case 0: e = rnd() % 3; break;			/* subnormal */
	case 1: e = 2045 + rnd() % 3; break;		/* huge, inf, NaN */
	case 2: e = 1023 + rnd() % 34; break;		/* integer range */
	case 3: e = 1023 - 151 + rnd() % 30; break;	/* float subnormal */
	case 4: e = 1023 + 120 + rnd() % 10; break;	/* float overflow */
	case 5: case 6: case 7: case 8:
		e = ((near >> 52 & 2047) + rnd() % 60 - 30) & 2047; break;
	default: e = rnd() % 2048;
	}
	return (rnd() & 1) << 63 | e << 52 | mantissa(52);
}

static uint32_t pattern32(uint32_t near)
{
	uint32_t e;

	switch (rnd() % 6) {
	case 0: e = rnd() % 3; break;
	case 1: e = 253 + rnd() % 3; break;
	case 2: return (uint32_t)rnd() >> rnd() % 32;
	case 3: e = rnd() % 256; break;
	default: e = ((near >> 23 & 255) + rnd() % 28 - 14) & 255;
	}
	return (uint32_t)((rnd() & 1) << 31 | e << 23 | mantissa(23));
}

/* Fill RAM with operands and expected[] with the results. */
static void prepare(uint16_t *in)
{
	uint64_t ua = 0x3ffull << 52, ub;
	int i;

	next = expected;
	for (i = 0; i < N; ++i) {
		volatile double a, b;
		volatile float fa, fb;
		uint32_t la, lb, l = 0;

		ua = pattern64(ua);
		ub = rnd() % 12 ? pattern64(ua) : ua ^ (rnd() & 1) << 63;
		if (rnd() % 2) {	/* exercise the binary32 side */
			la = pattern32(0x3f800000);
			lb = rnd() % 12 ? pattern32(la) : la ^ 0x80000000u;
			ua = (ua & ~0xffffffffull) | la;
			ub = (ub & ~0xffffffffull) | lb;
		}
		la = (uint32_t)ua;
		lb = (uint32_t)ub;
		memcpy((void *)&a, &ua, 8);
		memcpy((void *)&b, &ub, 8);
		memcpy((void *)&fa, &la, 4);
		memcpy((void *)&fb, &lb, 4);
		words(&in, ua, 4);
		words(&in, ub, 4);
		putd(a + b);
		putd(a - b);
		putd(a * b);
		putd(a / b);
		words(&next, (a < b) | (a <= b) << 1 | (a > b) << 2 |
		      (a >= b) << 3 | (a == b) << 4 | (a != b) << 5 |
		      !(a < b) << 6 | (a ? 1 : 0) << 7, 1);
		putf((float)a);
		putf(fa + fb);
		putf(fa * fb);
		putf(fa / fb);
		putf((float)(int32_t)la);
		putf((float)la);
		if (a > -2147483649.0 && a < 2147483648.0)
			l = (uint32_t)(int32_t)a;
		else if (a >= 0 && a < 4294967296.0)
			l = (uint32_t)a;
		words(&next, l, 2);
		putf(fa - fb);
	}
}

int main(int argc, char **argv)
{
	/* where each result starts, and its name */
	static const struct { int at; const char *name; } fields[] = {
		{ 0, "a + b" }, { 4, "a - b" }, { 8, "a * b" },
		{ 12, "a / b" }, { 16, "comparisons" }, { 17, "(float)a" },
		{ 19, "fa + fb" }, { 21, "fa * fb" }, { 23, "fa / fb" },
		{ 25, "(float)long" }, { 27, "(float)unsigned long" },
		{ 29, "(long)a" }, { 31, "fa - fb" }, { OUT_WORDS, 0 }
	};
	int batch, i, f, bad = 0;
	uint64_t cycles = 0;
	char err[256];

	hack = hack_new(NULL);
	state = strtoull(argv[2], 0, 10) * 1000003u;
	for (batch = 0; batch < atoi(argv[3]); ++batch) {
		hack_reset(hack);
		if (hack_load_file(hack, argv[1], err, sizeof(err)) < 0) {
			fprintf(stderr, "%s\n", err);
			return 2;
		}
		prepare((uint16_t *)hack->ram + IN);
		hack->ram[7999] = N;
		if (hack_run(hack, 200000000) != HACK_STOP_HALT) {
			printf("did not halt\n");
			return 1;
		}
		cycles += hack->cycles;
		for (i = 0; i < N; ++i)
			for (f = 0; fields[f].name; ++f) {
				int at = fields[f].at, k;
				int n = fields[f + 1].at - at;
				uint16_t *in = (uint16_t *)hack->ram + IN + 8 * i;
				uint16_t *got = (uint16_t *)hack->ram + OUT +
						i * OUT_WORDS + at;
				uint16_t *want = expected + i * OUT_WORDS + at;

				if (!memcmp(got, want, 2 * n) || ++bad > 10)
					continue;
				printf("%s: a %04x%04x%04x%04x b %04x%04x%04x"
				       "%04x got", fields[f].name, in[3], in[2],
				       in[1], in[0], in[7], in[6], in[5], in[4]);
				for (k = n; k--; )
					printf("%c%04x", k == n - 1 ? ' ' : '_', got[k]);
				printf(" want");
				for (k = n; k--; )
					printf("%c%04x", k == n - 1 ? ' ' : '_', want[k]);
				printf("\n");
			}
	}
	printf("%d operand pairs, %d wrong results, %.0f cycles per pair\n",
	       batch * N, bad, (double)cycles / batch / N);
	return bad != 0;
}
