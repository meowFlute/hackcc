/* A second file, with a static name that the first one has as well */
#include <stdint.h>

static int64_t table[3] = { -1, 1LL << 40, 5 };

int64_t sum(int n)
{
	int64_t s = 0;

	for (int i = 0; i < n; i++)
		s += table[i] / 3;
	return s;
}
