/*
 * What the front end has to know about Hack: every object is made of 16-bit
 * words, and a word is the smallest thing with an address.
 */
#ifndef HACK_MACDEFS_H
#define HACK_MACDEFS_H

/* A character constant 'AB' is 'A' << 8 | 'B'. */
#define makecc(val, i)	lastcon = (lastcon << 8) | ((val) & 0377)

/*
 * Positions in a frame count from SP as it was on entry. Automatics go up from
 * there; the return address is at -1, and parameters go down from -2. (With a
 * hidden result pointer at -2, bfcode() moves them one word further.)
 */
#define ARGINIT		16
#define AUTOINIT	0

#define SZCHAR		16
#define SZBOOL		16
#define SZSHORT		16
#define SZINT		16
#define SZLONG		32
#define SZLONGLONG	64
#define SZFLOAT		32
#define SZDOUBLE	64
#define SZLDOUBLE	64
#define SZPOINT(t)	16

#define ALCHAR		16
#define ALBOOL		16
#define ALSHORT		16
#define ALINT		16
#define ALLONG		16
#define ALLONGLONG	16
#define ALFLOAT		16
#define ALDOUBLE	16
#define ALLDOUBLE	16
#define ALPOINT		16
#define ALSTACK		16

#define MIN_CHAR	(-0x7fff-1)
#define MAX_CHAR	0x7fff
#define MAX_UCHAR	0xffff
#define MIN_SHORT	(-0x7fff-1)
#define MAX_SHORT	0x7fff
#define MAX_USHORT	0xffff
#define MIN_INT		(-0x7fff-1)
#define MAX_INT		0x7fff
#define MAX_UNSIGNED	0xffff
#define MIN_LONG	(-0x7fffffff-1)
#define MAX_LONG	0x7fffffff
#define MAX_ULONG	0xffffffff
#define MIN_LONGLONG	0x8000000000000000LL
#define MAX_LONGLONG	0x7fffffffffffffffLL
#define MAX_ULONGLONG	0xffffffffffffffffULL

#define BOOL_TYPE	INT
#define WCHAR_TYPE	UNSIGNED
#define SIZET		UNSIGNED
#define ENUMSIZE(high, low)	INT
#define CHARCAST(x)	(short)(x)

typedef long long CONSZ;
typedef unsigned long long U_CONSZ;
typedef long long OFFSZ;

#define CONFMT	"%lld"
#define LABFMT	".S%d"		/* data without a name of its own */

#undef FIELDOPS
#define TARGET_ENDIAN	TARGET_LE
#define MYINSTRING
#define MYALIGN
#define MYBFINIT
#define MYDOTFILE
#define printdotfile(x)

#define FPREG	0		/* REG node: SP on entry */

#define MAXREGS	0
#define NPERMREG	0
#define szty(t)	1		/* numbers a temporary takes */
#define NO_COMPLEX

#define STABS			/* debug.c */
#define HOST_FLOAT		/* hostfloat.c */
#define USE_IEEEFP_32
#define USE_IEEEFP_64
#define FLT_FP		IEEEFP_32
#define FLT_PREFIX	IEEEFP_32
#define DBL_PREFIX	IEEEFP_64
#define LDBL_PREFIX	IEEEFP_64
#define DEFAULT_FPI_DEFS { &fpi_binary32, &fpi_binary64, &fpi_binary64 }

#endif
