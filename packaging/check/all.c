/* A bit of everything: headers, the runtime, floating point, strings */
#include <float.h>
#include <libhack.h>
#include <stdbool.h>
#include <stdint.h>

int64_t sum(int);

static const char *const table[] = { "one", "two", "three" };
static double half = 0.5, big = DBL_MAX;
static float third = 1.0F / 3;

static inline int length(int n)
{
	char copy[n + 1];
	const char *s = table[n % 3];
	int i;

	for (i = 0; i < n && s[i]; i++)
		copy[i] = s[i];
	copy[i] = 0;
	return (int)strlen(copy);
}

int main(void)
{
	bool ok = big > half && third < half;

	return length(5) * 100 + (int)(sum(3) >> 32) + ok * (int)(third * 30 + half);
}
