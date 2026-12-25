/* What the C programs use of POSIX and the C library of Windows lacks. packaging/build.sh
 * includes it before every file there; the sources know nothing of Windows. */
#ifndef HACKCC_WINDOWS_H
#define HACKCC_WINDOWS_H

#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* No CR LF, neither in what one program of ours gives another nor in files */
__attribute__((constructor)) static void binary_files(void)
{
	_set_fmode(_O_BINARY);
	_setmode(0, _O_BINARY);
	_setmode(1, _O_BINARY);
}

#define ffs(x) __builtin_ffs(x)
#define realpath(path, buffer) _fullpath(buffer, path, _MAX_PATH)
#define getline windows_getline
#define strlcpy windows_strlcpy
#define strlcat windows_strlcat

__attribute__((unused)) static long long windows_getline(char **line, size_t *size, FILE *fp)
{
	size_t n = 0;
	int c = EOF;

	while (c != '\n' && (c = getc(fp)) != EOF) {
		if (n + 2 > *size)
			*line = realloc(*line, *size = 2 * *size + 128);
		if (*line == NULL)
			exit(1);
		/* a file with CR LF is as good as one with LF */
		if (c == '\n' && n > 0 && (*line)[n - 1] == '\r')
			n--;
		(*line)[n++] = c;
	}
	if (n == 0)
		return -1;
	(*line)[n] = 0;
	return n;
}

__attribute__((unused)) static size_t windows_strlcpy(char *to, const char *from, size_t size)
{
	if (size)
		snprintf(to, size, "%s", from);
	return strlen(from);
}

__attribute__((unused)) static size_t windows_strlcat(char *to, const char *from, size_t size)
{
	size_t n = strlen(to);

	return n + windows_strlcpy(to + n, from, n < size ? size - n : 0);
}

#endif
