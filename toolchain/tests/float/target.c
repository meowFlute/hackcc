/* Runs every floating-point operation on vectors placed in RAM by host.c. */
#define N (*(int *)7999)
#define IN ((unsigned *)8000)
#define OUT_WORDS 33

union d { double d; unsigned w[4]; };
union f { float f; unsigned w[2]; };
union l { long l; unsigned long u; unsigned w[2]; };

static unsigned *out;

static void putd(double x)
{
	union d u;

	u.d = x;
	*out++ = u.w[0];
	*out++ = u.w[1];
	*out++ = u.w[2];
	*out++ = u.w[3];
}

static void putf(float x)
{
	union f u;

	u.f = x;
	*out++ = u.w[0];
	*out++ = u.w[1];
}

int main(void)
{
	unsigned *in = IN;
	int i, k;
	union d a, b;
	union f fa, fb;
	union l l;

	out = IN + 8 * N;
	for (i = 0; i < N; ++i) {
		for (k = 0; k < 4; ++k)
			a.w[k] = *in++;
		for (k = 0; k < 4; ++k)
			b.w[k] = *in++;
		putd(a.d + b.d);
		putd(a.d - b.d);
		putd(a.d * b.d);
		putd(a.d / b.d);
		*out++ = (a.d < b.d) | (a.d <= b.d) << 1 | (a.d > b.d) << 2 |
			 (a.d >= b.d) << 3 | (a.d == b.d) << 4 |
			 (a.d != b.d) << 5 | !(a.d < b.d) << 6 |
			 (a.d ? 1 : 0) << 7;
		putf((float)a.d);
		/* the low words double as binary32 and integer operands */
		fa.w[0] = a.w[0];
		fa.w[1] = a.w[1];
		fb.w[0] = b.w[0];
		fb.w[1] = b.w[1];
		putf(fa.f + fb.f);
		putf(fa.f * fb.f);
		putf(fa.f / fb.f);
		l.w[0] = a.w[0];
		l.w[1] = a.w[1];
		putf((float)l.l);
		putf((float)l.u);
		l.l = 0;
		if (a.d > -2147483649.0 && a.d < 2147483648.0)
			l.l = (long)a.d;
		else if (a.d >= 0 && a.d < 4294967296.0)
			l.u = (unsigned long)a.d;
		*out++ = l.w[0];
		*out++ = l.w[1];
		putf(fa.f - fb.f);
	}
	return 0;
}
