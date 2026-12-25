#ifndef T16
#define T16 int
#define TU16 unsigned int
#endif
typedef T16 i16; typedef TU16 u16; typedef long i32; typedef unsigned long u32;
#ifdef WIDE
typedef long long i64; typedef unsigned long long u64;
#define LLK(n) ((long long)(n##LL))
#define ULLK(n) ((unsigned long long)(n##ULL))
#endif
typedef float f32; typedef double f64;
#define FK(x) (x)
#define DK(x) (x)
#define K(n) ((int)(n))
#define UK(n) ((unsigned int)(n##U))
#define LK(n) ((long)(n##L))
#define ULK(n) ((unsigned long)(n##UL))
#define X(e) (e)
#define B2(e) (e)
#define WORD u16
#define UW(x) (x)
