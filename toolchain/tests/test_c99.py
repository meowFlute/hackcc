#!/usr/bin/env python3
"""C99 beyond C89, for a freestanding implementation: a small program for each
feature, whose result says whether it works. (name, result, source)"""
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

from emulator import HACKEMU

HACK_CC = Path(__file__).resolve().parents[2] / "scripts" / "hack-cc"

# The top of the heap: equal before and after if nothing was left there
MARK = """
void *malloc(unsigned);
void free(void *);
static unsigned mark(void)
{
    void *p = malloc(1);
    free(p);
    return (unsigned)p;
}
"""

LANGUAGE = [
    ("mixed declarations", 2, r"""
int main(void){int a=1; a++; int b=a; return b; }
"""),
    ("for-loop declarations", 6, r"""
int main(void){int s=0; for(int i=0;i<4;i++) s+=i; return s; }
"""),
    ("// comments", 1, r"""
int main(void){return 1; // x
}
"""),
    ("designated init: array", 15, r"""
int main(void){int a[5]={[3]=7,8}; return a[3]+a[4]; }
"""),
    ("designated init: struct", 4, r"""
int main(void){struct{int a,b; }s={.b=4}; return s.a+s.b; }
"""),
    ("designated init: nested", 56, r"""
int main(void){struct{int a[3]; struct{int x,y; }p; }s={.a[1]=5,.p.y=6};
return s.a[1]*10+s.p.y; }
"""),
    ("compound literal", 3, r"""
int main(void){int *p=(int[]){1,2,3}; return p[2]; }
"""),
    ("compound literal, file scope", 2, r"""
int *p=(int[]){1,2,3};
int main(void){return p[1]; }
"""),
    ("non-constant aggregate init", 4, r"""
int main(void){int n=3; int a[2]={n,n+1}; return a[1]; }
"""),
    ("flexible array member", 1, r"""
struct s{int n; int d[]; };
int main(void){return sizeof(struct s); }
"""),
    ("VLA", 3, r"""
int main(void){int n=4; int a[n]; for(int i=0;i<n;i++)a[i]=i; return a[3];
}
"""),
    ("VLA sizeof", 4, r"""
int main(void){int n=4; int a[n]; return sizeof a; }
"""),
    ("VLA parameter", 6, r"""
int f(int n,int k,int a[n][k]){return a[1][2]; }
int main(void){int a[2][3]={{1,2,3},{4,5,6}}; return f(2,3,a); }
"""),
    ("static in array parameter", 2, r"""
int f(int a[static 2]){return a[1]; }
int main(void){int a[2]={1,2}; return f(a); }
"""),
    ("restrict", 5, r"""
void f(int*restrict a,const int*restrict b){*a=*b; }
int main(void){int a=5,b; f(&b,&a); return b; }
"""),
    ("_Bool", 2, r"""
int main(void){_Bool b=256; return b+(_Bool)0.5; }
"""),
    ("_Bool from pointer", 1, r"""
int main(void){int x; _Bool b=&x; return b; }
"""),
    ("long long add", 15, r"""
int main(void){long long a=0x100000000LL; a+=5;
return (int)(a>>32)*10+(int)a; }
"""),
    ("long long 64-bit multiply", 12, r"""
int main(void){long long a=3000000000LL; a*=4;
return (int)(a/1000000000LL); }
"""),
    ("sizeof long long is 64 bits", 4, r"""
int main(void){return sizeof(long long); }
"""),
    ("inline", 3, r"""
static inline int f(int a){return a+1; }
int main(void){return f(2); }
"""),
    ("__func__", 109, r"""
int main(void){return __func__[0]; }
"""),
    ("variadic macros", 7, r"""
int f(int a,int b,int c){return a+b*c; }
#define F(...) f(__VA_ARGS__)
int main(void){return F(1,2,3); }
"""),
    ("empty macro arguments", 4, r"""
#define F(a,b) a b
int main(void){return F(4,); }
"""),
    ("_Pragma", 1, r"""
int main(void){_Pragma("x") return 1; }
"""),
    ("hex float", 12, r"""
int main(void){return (int)0x1.8p3; }
"""),
    ("universal characters \\u", 1, r"""
int main(void){return "\u00e9"[0]!=0; }
"""),
    ("digraphs, iso646", 2, r"""
int main(void){int a<:2:>=<%1,2%>; return a<:1:>; }
"""),
    ("va_copy", 44, r"""
#include <stdarg.h>
int f(int n,...){va_list a,b; va_start(a,n); va_copy(b,a);
int r=va_arg(a,int); va_end(a); r=r*10+va_arg(b,int); va_end(b); return r;
}int main(void){return f(0,4); }
"""),
    ("float evaluation (double)", 6, r"""
int main(void){double d=1.5; return (int)(d*4); }
"""),
    ("enum trailing comma", 1, r"""
enum{A,B,};
int main(void){return B; }
"""),
    ("implicit return 0 of main", 0, r"""
int main(void){int x=5; x++; }
"""),
    ("idempotent qualifiers", 3, r"""
typedef const int ci; const ci c=3;
int main(void){return c; }
"""),
    ("hosted", 1, r"""
#if __STDC_HOSTED__ == 0 && __STDC_VERSION__ == 199901L && __STDC__ == 1
int main(void){return 1; }
#endif
"""),
    ("array of rvalue struct", 3, r"""
struct s{int a[3]; }; struct s f(void){struct s x={{1,2,3}}; return x;
}int main(void){return f().a[2]; }
"""),
    ("[*] prototype", 4, r"""
int f(int n,int a[*]); int f(int n,int a[n]){return a[n-1];
}int main(void){int a[2]={3,4}; return f(2,a); }
"""),
    ("extern inline", 9, r"""
inline int f(int a){return a*3; }extern int f(int);
int main(void){return f(3); }
"""),
    ("bool bit-field", 2, r"""
struct{_Bool a:1; _Bool b:1; }s; int main(void){s.a=4; s.b=0;
return s.a*2+s.b; }
"""),
    ("bool ++", 1, r"""
int main(void){_Bool b=0; b++; b++; return b; }
"""),
    ("pragma STDC", 1, r"""
#pragma STDC FP_CONTRACT OFF
int main(void){return 1; }
"""),
    ("stringize VA", 5, r"""
#define S(...) #__VA_ARGS__
int main(void){return sizeof S(a, b); }
"""),
    ("designator override", 95, r"""
int main(void){int a[4]={1,2,[1]=9,[3]=5}; struct{int x,y,z;
}s={.y=1,2,.x=3}; return a[1]*10+a[2]+s.z+s.x; }
"""),
    ("array size from designator", 8, r"""
int a[]={[7]=1}; int main(void){return sizeof a; }
"""),
    ("compound literal struct address", 12, r"""
struct p{int x,y; }; int f(struct p*q){return q->x*10+q->y;
}int main(void){return f(&(struct p){.y=2,.x=1}); }
"""),
    ("compound literal in loop", 3, r"""
int main(void){int s=0; for(int i=0;i<3;i++){int*p=(int[2]){i}; s+=*p+p[1];
}return s; }
"""),
    ("for scope", 7, r"""
int main(void){int i=7; for(int i=0;i<3;i++){int i=9; (void)i; }return i; }
"""),
    ("if scope", 2, r"""
int main(void){int n=0; if((struct{int a;}){1}.a)n=2; return n; }
"""),
    ("UCN identifier", 4, r"""
int main(void){int \u00e9t=4; return \u00e9t; }
"""),
    ("hex float forms", 22, r"""
int main(void){return (int)(0x.8p1+0x1P+4f+0XAp-1); }
"""),
    ("long identifiers", 2, r"""
int aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaab=1,aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaac=2;
int main(void){return aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaac;
}
"""),
    ("qualified array param", 6, r"""
int f(int a[const static 2]){return a[1]; }int main(void){int a[]={1,6};
return f(a); }
"""),
    ("typedef redecl in for", 10, r"""
int main(void){int s=0; for(unsigned char c=0,d=5;c<d;c++)s+=c; return s; }
"""),
    ("float division trunc", -31, r"""
int main(void){return -7/2*10+-7%2; }
"""),
    ("flexible member use", 11, r"""
void*malloc(unsigned); struct s{int n; long d[]; };
int main(void){struct s*p=malloc(sizeof *p+3*sizeof(long)); p->d[2]=70000L;
return (int)(p->d[2]-69990)+sizeof *p; }
"""),
    ("__func__ in inline", 104, r"""
static inline int f(void){return sizeof __func__+__func__[0];
}int main(void){return f(); }
"""),
    ("iso646, stdbool", 5, r"""
#include <iso646.h>
#include <stdbool.h>
int main(void){bool a=true;
return (a and not false)*2+(6 bitand 3)+__bool_true_false_are_defined; }
"""),
    ("float.h", 17, r"""
#include <float.h>
int main(void){return FLT_EVAL_METHOD*100+DECIMAL_DIG; }
"""),
    ("mixed labels", 3, r"""
int main(void){int i=0; again:; int j=i++; if(j<3)goto again; return j; }
"""),
    ("u64 to preproc", 1, r"""
#if 18446744073709551615u == -1
int main(void){return 1; }
#endif
"""),
    ("nested VLA type param", 11, r"""
int f(int n,int m,int (*a)[n][m]){return (*a)[1][2]+sizeof *a;
}int main(void){int n=2,m=3; int a[n][m]; a[1][2]=5; return f(n,m,&a); }
"""),
]

LONG_LONG = [
    ("params", 13, r"""
long long f(int a,long long b,long c,unsigned long long d){return a+b*c-d;
}int main(void){return (int)(f(3,5000000000LL,4,19999999990ULL)); }
"""),
    ("fn pointer", 5, r"""
long long g(long long x){return x>>33;
}int main(void){long long (*p)(long long)=g; return (int)p(5LL<<33); }
"""),
    ("struct", 57, r"""
struct s{int a; long long q; int b; }x[3]; int main(void){struct s y;
x[2].q=-7; x[2].b=2; y=x[2]; y.q*=y.q; return (int)y.q+y.b+sizeof y; }
"""),
    ("bit-field", 20, r"""
struct{unsigned long long a:40; unsigned b:3; }s;
int main(void){s.a=0xffffffffffLL; s.b=5; return (int)(s.a>>36)+s.b; }
"""),
    ("bit-fields of several words", 511, r"""
struct s { int a : 5; unsigned long l : 20; long m : 18; unsigned long long q : 37;
    int b : 3; long long r : 64; int c; };
struct s x = { -3, 0xabcde, -70000, 0x123456789aULL, 2, -5, 9 };
int main(void)
{
    struct s y = x, z;
    int r = (x.a == -3) + (x.l == 0xabcde) * 2 + (x.m == -70000) * 4 +
        (x.q == 0x123456789aULL) * 8 + (x.b == 2) * 16 + (x.r == -5) * 32 + (x.c == 9) * 64;
    z.a = x.a; z.l = y.l; z.m = y.m; z.q = y.q; z.b = y.b; z.r = y.r; z.c = 1;
    z.q++; z.m -= 1; z.l <<= 1;
    return r + (z.a == -3 && z.l == 0x579bc && z.b == 2 && z.r == -5) * 128 +
        (z.q == 0x123456789bULL && z.m == -70001) * 256;
}
"""),
    ("switch", 1234, r"""
int f(long long x){switch(x){case 1:return 1; case 0x100000000LL:return 2;
case -1:return 3; default:return 4;
}}int main(void){return f(1)*1000+f(0x100000000LL)*100+f(-1)*10+f(1LL<<48|1);
}
"""),
    ("ternary", 4, r"""
int main(void){long long a=3,b=1LL<<40; long long c=a>b?a:b;
return (int)(c>>38); }
"""),
    ("global init", 17, r"""
long long a=-2,b[3]={1,2LL<<35}; unsigned long long c=~0ULL;
int main(void){return (int)(b[1]>>34)+(int)a+(int)(c>>60); }
"""),
    ("comma, chained", 25, r"""
int main(void){long long a,b; int i; a=b=i=5; return (int)(a+b,a*b); }
"""),
    ("inc dec", 102, r"""
int main(void){long long a=0xffffffffLL; a++; long long b=a--; --a;
return (int)(b>>32)*100+(int)(b-a); }
"""),
    ("logic", 109, r"""
int main(void){long long a=1LL<<50; int r=0; if(a)r|=1; if(!a)r|=2;
if(a&&1)r|=4; r|=(a||0)<<3; while(a){a>>=10; r+=16; }return r; }
"""),
    ("_Bool", 1, r"""
int main(void){long long a=1LL<<50; _Bool b=a; return b; }
"""),
    ("varargs", 45, r"""
#include <stdarg.h>
long long f(int n,...){va_list a; va_start(a,n); int i=va_arg(a,int);
long long q=va_arg(a,long long); return q+i+va_arg(a,int);
}int main(void){return (int)(f(1,2,1LL<<34,3)>>32)*10+(int)f(0,2,0LL,3); }
"""),
    ("float", 1, r"""
int main(void){long long a=16777217LL*(1LL<<30)+1; float f=a;
return f==(float)(16777218.0*(1LL<<30)); }
"""),
    ("float unsigned", 7, r"""
int main(void){unsigned long long a=~0ULL; double d=a; float f=a;
return (d==18446744073709551616.0)+(f==18446744073709551616.0f)*2+((unsigned long long)9223372036854775808.0==1ULL<<63)*4;
}
"""),
    ("shift by long", 6, r"""
int main(void){long n=33; long long m=2; return (int)((1LL<<n)>>32)+(1<<m);
}
"""),
    ("cast ptr", 8, r"""
int g; int main(void){long long p=(long long)&g; int *q=(int*)p; *q=8;
return g; }
"""),
    ("static local", 11, r"""
int f(void){static long long n=0xffffffffLL; n++;
return (int)(n>>32)*10+(int)n; }int main(void){f(); return f(); }
"""),
    ("const types", 4244, r"""
int main(void){return sizeof(3000000000)*1000+sizeof(0x80000000)*100+sizeof(0xffffffffff)*10+sizeof(1LL);
}
"""),
    ("cpp", 1, r"""
#if 0x7fffffffffffffff > 0 && (1LL<<40) > 1 && -1 > 0u
int main(void){return 1; }
#else
int main(void){return 0; }
#endif
"""),
    ("stdint", 63, r"""
#include <stdint.h>
#include <limits.h>
int main(void){int64_t a=INT64_MIN; uint_fast8_t b=255;
int32_t c=INT32_MIN;
return (a<0)+(ULLONG_MAX==UINT64_MAX)*2+(c==INT32_MIN)*4+(sizeof(int_least8_t)==1)*8+(INT64_C(1)<<40>0)*16+(LLONG_MIN==INTMAX_MIN)*32;
}
"""),
    ("recursion", 2432, r"""
long long f(int n){return n<2?1:n*f(n-1);
}int main(void){return (int)(f(20)/1000000000000000LL); }
"""),
    ("mod", -1357, r"""
int main(void){long long a=-1234567890123LL;
return (int)(a%1000)+(int)(a/1000000000); }
"""),
    ("pointer", 208, r"""
int main(void){long long v[4]={1,2,3,4},*p=v; p++; *p+=1LL<<33; p[1]=*p;
p++; return (int)(p-v)*100+(int)(*p>>30); }
"""),
]

VARIABLE_ARRAYS = [
    ("2d", 55, r"""
int f(int n,int m){int a[n][m]; int i,j,s=0;
for(i=0;i<n;i++)for(j=0;j<m;j++)a[i][j]=i*10+j;
for(i=0;i<n;i++)s+=a[i][m-1]; return s+sizeof a+sizeof a[0];
}int main(void){return f(3,4); }
"""),
    ("loop frees", 1501, r"""
MARK
int main(void){unsigned m=mark(); int s=0; for(int i=1;i<300;i++){int a[i];
a[i-1]=i; a[0]=1; s+=a[i-1]&1; }return s*10+(m-mark()<310u); }
"""),
    ("continue break goto", 1641, r"""
MARK
int f(int n){int s=0; for(int i=0;i<200;i++){int a[n]; a[0]=i;
if(i%3==0)continue; if(i==190)break; {int b[n+i]; b[n]=1;
if(i%5==0)goto next; s+=b[n]; }next:s+=a[0]&1; }return s;
}int main(void){unsigned m=mark(); int r=f(100); return r*10+(mark()==m); }
"""),
    ("outer survives", 561, r"""
int f(int n){int a[n]; a[0]=5; a[n-1]=6; for(int i=0;i<50;i++){int b[n];
for(int j=0;j<n;j++)b[j]=9; {int c[2*n]; for(int j=0;j<2*n;j++)c[j]=8;
}}int d[n]; for(int j=0;j<n;j++)d[j]=1; return a[0]*100+a[n-1]*10+d[0];
}int main(void){return f(20); }
"""),
    ("recursion", 2101, r"""
MARK
int f(int n){int a[n+1]; a[n]=n; a[0]=n; if(n)a[0]+=f(n-1);
return a[0]+a[n]-n; }int main(void){unsigned m=mark(); int r=f(20);
return r*10+(m==mark()); }
"""),
    ("return in the middle", 191, r"""
MARK
int f(int n){int a[n]; a[0]=n; if(n>5){int b[n]; b[1]=7; return b[1]+a[0];
}return a[0]; }int main(void){unsigned m=mark();
return (f(9)+f(3))*10+(m==mark()); }
"""),
    ("struct result", 1231, r"""
MARK
struct s{int a,b,c; }; struct s f(int n){struct s v[n]; v[n-1].a=1;
v[n-1].b=2; v[n-1].c=3; return v[n-1]; }int main(void){unsigned m=mark();
struct s x=f(4); return x.a*1000+x.b*100+x.c*10+(m==mark()); }
"""),
    ("double/long/ll result", 512, r"""
double d(int n){double a[n]; a[n-1]=2.5; return a[n-1]*2;
}long l(int n){long a[n]; a[1]=70000; return a[1];
}long long q(int n){long long a[n]; a[2]=1LL<<40; return a[2];
}int main(void){return (int)d(3)*100+(int)(l(2)-69999)*10+(int)(q(3)>>39);
}
"""),
    ("typedef", 37, r"""
int main(void){int n=3; typedef int T[n]; n=10; T a; a[2]=4;
return sizeof(T)*10+sizeof a+a[2]; }
"""),
    ("pointer to array", 127, r"""
int f(int n,int (*p)[n]){return p[1][0]+sizeof *p;
}int main(void){int a[2][5]; a[1][0]=7; int n=5; int (*q)[n]=a;
return f(5,a)*10+q[1][0]; }
"""),
    ("sizeof type", 30, r"""
int main(void){int n=6; return sizeof(int[n])+sizeof(long[n][2]); }
"""),
    ("size once", 41, r"""
int k; int g(void){return ++k; }int main(void){int a[g()+3]; a[3]=1;
return sizeof a*10+k; }
"""),
    ("pointer arithmetic", 65, r"""
int main(void){int n=8; int a[n]; int *p=a+2,*q=&a[n]; a[2]=5;
return (q-p)*10+*p; }
"""),
    ("switch around", 39, r"""
int f(int x,int n){int r=0; switch(x){case 1:{int a[n]; a[0]=3; r=a[0];
break; }case 2:r=9; }return r; }int main(void){return f(1,4)*10+f(2,4); }
"""),
    ("do while", 4951, r"""
MARK
int main(void){unsigned m=mark(); int i=0,s=0; do{int a[i+1]; a[i]=i;
s+=a[i]; }while(++i<100); return s+(m-mark()<120u); }
"""),
    ("always_inline", 361, r"""
MARK
static inline __attribute__((always_inline)) int f(int n){int a[n];
a[n-1]=n; return a[n-1]; }int main(void){unsigned m=mark(); int s=0;
for(int i=1;i<9;i++)s+=f(i); return s*10+(m==mark()); }
"""),
    ("static inline", 361, r"""
MARK
static inline int f(int n){int a[n]; a[n-1]=n; return a[n-1];
}int main(void){unsigned m=mark(); int s=0; for(int i=1;i<9;i++)s+=f(i);
return s*10+(m==mark()); }
"""),
    ("char VLA, volatile", 3, r"""
int main(void){int n=3; volatile char c[n]; c[0]=1; c[2]=2;
return c[0]+c[2]; }
"""),
    ("heap kept", 6, r"""
MARK
int main(void){int *h=malloc(5); h[4]=6; for(int i=1;i<20;i++){int a[i];
a[0]=0; int *g=malloc(3); g[2]=i; a[i-1]=1; if(g[2]!=i)return 1; free(g);
}return h[4]; }
"""),
]

# Each breaks a constraint. The message, and the program
ERRORS = [
    ("C99 does not have functions without a type",
     "f(void) { return 1; } int main(void) { return f(); }"),
    ("C99 does not have declarations without a type",
     "static x; int main(void) { return x; }"),
    ("function 'g' is not declared",
     "int main(void) { return g(); } int g(void) { return 1; }"),
    ("return value required",
     "int f(void) { return; } int main(void) { f(); return 1; }"),
    ("return with a value in a void function",
     "void f(void) { return 1; } int main(void) { f(); return 0; }"),
    ("invalid use of 'restrict'", "int restrict x; int main(void) { return 0; }"),
    ("'a' has a variable size but static storage",
     "int main(void) { int n = 3; static int a[n]; return 0; }"),
    ("", "int n; int a[n]; int main(void) { return 0; }"),
    ("", "int main(void) { int n = 3; int a[n] = {1}; return a[0]; }"),
    ("", "int main(void) { int n = 3; struct { int a[n]; } s; return sizeof s; }"),
    ("jump into the scope of an array of variable size",
     "int main(void) { int n = 3; goto x; int a[n]; x: a[0] = 1; return a[0]; }"),
    ("jump into the scope of an array of variable size",
     "int main(void) { int n = 3; { int a[n]; x: a[0] = 1; if (a[0]) return 1; } "
     "goto x; }"),
    ("jump into the scope of an array of variable size",
     "int main(void) { int n = 3; switch (n) { int a[n]; case 3: a[0] = 1; "
     "return a[0]; } return 0; }"),
]


class C99Tests(unittest.TestCase):
    def run_all(self, programs, levels=("-O0", "-O1", "-Os")):
        with tempfile.TemporaryDirectory() as work:
            source, program = Path(work) / "test.c", Path(work) / "test.elf"
            for name, expected, text in programs:
                source.write_text(text.replace("MARK", MARK))
                for level in levels:
                    with self.subTest(name=name, level=level):
                        subprocess.run([HACK_CC, "-w", "--std=c99", level,
                                        source, "-o", program], check=True)
                        output = subprocess.run(
                            [HACKEMU, "-n", "90000000", "-d", "R13", program],
                            capture_output=True, text=True, check=True).stdout
                        result = re.search(r"=\s*(-?\d+)", output).group(1)
                        self.assertEqual(int(result), expected)

    def test_language(self):
        self.run_all(LANGUAGE[::2])

    def test_more_language(self):
        self.run_all(LANGUAGE[1::2])

    def test_long_long(self):
        self.run_all(LONG_LONG)

    def test_arrays_of_variable_size(self):
        self.run_all(VARIABLE_ARRAYS)

    def test_errors(self):
        with tempfile.TemporaryDirectory() as work:
            source = Path(work) / "test.c"
            for message, text in ERRORS:
                source.write_text(text + "\n")
                with self.subTest(text=text):
                    result = subprocess.run(
                        [HACK_CC, "--std=c99", source, "-o",
                         Path(work) / "test.elf"], capture_output=True, text=True)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn(f"error: {message}", result.stderr)
                    self.assertNotIn("compiler error", result.stderr)

    def test_c89_programs_may_still_do_it(self):
        with tempfile.TemporaryDirectory() as work:
            source = Path(work) / "test.c"
            source.write_text("f(x) { return x + g(); } "
                              "int main(void) { return f(1); } g() { return 2; }\n")
            for options in ([], ["--std=c89"]):
                subprocess.run([HACK_CC, "-w", *options, source, "-o",
                                Path(work) / "test.elf"], check=True)


if __name__ == "__main__":
    unittest.main()
