/* Software floating point: compare FA with FB. */
#include "hack_float.h"

static int is_nan(const unsigned *w)
{
	unsigned top = w[3] & 0x7fffU;

	return top > 0x7ff0U || (top == 0x7ff0U && (w[0] | w[1] | w[2]));
}

/* -1, 0 or 1; 2 if unordered */
int __hack_f64_cmp(void)
{
	unsigned a = FA[3], b = FB[3];
	int less, i;

	if (is_nan(FA) || is_nan(FB))
		return 2;
	if (!(((a | b) & 0x7fffU) | FA[0] | FA[1] | FA[2] |
	      FB[0] | FB[1] | FB[2]))
		return 0;	/* zeros of any sign */
	less = (int)a < 0 ? -1 : 1;
	if ((int)(a ^ b) < 0)
		return less;
	for (i = 3; i >= 0; --i)
		if (FA[i] != FB[i])
			return FA[i] < FB[i] ? -less : less;
	return 0;
}
