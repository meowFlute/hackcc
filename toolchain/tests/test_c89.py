#!/usr/bin/env python3
"""C89 conformance checks for hackcc.

Covers required diagnostics, valid constructs, minimum translation limits,
semantics at every optimization level, and bit-exact floating point.
"""
import concurrent.futures as cf
import itertools
import os
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

import emulator
from emulator import HACKEMU

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
HACK_CC = ROOT / "scripts" / "hack-cc"
JOBS = min(4, os.cpu_count() or 1)

# Each breaks a C89 syntax rule or constraint: a diagnostic is required.
VIOLATIONS = {
    'undeclared':
        'int f(void){return x;}',
    'missing_semi':
        'int a\nint b;',
    'dup_label':
        'int f(void){l:;l:;return 0;}',
    'goto_nolabel':
        'int f(void){goto l;return 0;}',
    'break_out':
        'int f(void){break;return 0;}',
    'continue_out':
        'int f(void){continue;return 0;}',
    'case_out':
        'int f(void){case 1:;return 0;}',
    'default_out':
        'int f(void){default:;return 0;}',
    'dup_case':
        'int f(void){switch(1){case 1:;case 1:;}return 0;}',
    'dup_default':
        'int f(void){switch(1){default:;default:;}return 0;}',
    'case_nonconst':
        'int f(int x){switch(1){case x:;}return 0;}',
    'switch_float':
        'int f(double d){switch(d){case 1:;}return 0;}',
    'if_struct':
        'struct s{int a;};int f(struct s x){if(x)return 1;return 0;}',
    'assign_const':
        'int f(void){const int x=1;x=2;return x;}',
    'assign_const_member':
        'struct s{const int a;};int f(struct s x){x.a=1;return 0;}',
    'inc_const':
        'int f(const int x){x++;return x;}',
    'assign_rvalue':
        'int f(void){1=2;return 0;}',
    'assign_array':
        'int f(void){int a[2],b[2];a=b;return 0;}',
    'ptr_int':
        'int f(void){int*p;p=5;return 0;}',
    'int_ptr':
        'int f(void){int x;int*p=0;x=p;return x;}',
    'ptr_mismatch':
        'int f(void){int*p=0;long*q;q=p;return 0;}',
    'ptr_qual':
        'int f(void){const int*p=0;int*q;q=p;return 0;}',
    'struct_mismatch':
        'struct a{int x;};struct b{int x;};int f(struct a s){struct b t;t=s;return 0;}',
    'deref_int':
        'int f(void){int x=0;return *x;}',
    'deref_void':
        'int f(void){void*p=0;return *p;}',
    'addr_rvalue':
        'int f(void){return &1==0;}',
    'addr_register':
        'int f(void){register int x;return &x!=0;}',
    'addr_bitfield':
        'struct s{int a:3;};int f(struct s*p){return &p->a!=0;}',
    'sizeof_bitfield':
        'struct s{int a:3;};int f(struct s*p){return sizeof(p->a);}',
    'sizeof_func':
        'int g(void);int f(void){return sizeof(g);}',
    'sizeof_incomplete':
        'struct s;int f(void){return sizeof(struct s);}',
    'sizeof_void':
        'int f(void){return sizeof(void);}',
    'call_nonfunc':
        'int f(void){int x=0;return x();}',
    'too_few':
        'int g(int,int);int f(void){return g(1);}',
    'too_many':
        'int g(int);int f(void){return g(1,2);}',
    'arg_type':
        'int g(int*);int f(void){return g(1.5);}',
    'no_member':
        'struct s{int a;};int f(struct s x){return x.b;}',
    'arrow_nonptr':
        'struct s{int a;};int f(struct s x){return x->a;}',
    'dot_ptr':
        'struct s{int a;};int f(struct s*x){return x.a;}',
    'mod_float':
        'int f(void){return 1.0%2;}',
    'shift_float':
        'int f(void){return 1.0<<2;}',
    'and_float':
        'int f(void){return 1.0&2;}',
    'compl_float':
        'int f(void){return ~1.0;}',
    'neg_ptr':
        'int f(void){int*p=0;return -p!=0;}',
    'add_ptrs':
        'int f(void){int*p=0,*q=0;return p+q!=0;}',
    'sub_ptr_types':
        'int f(void){int*p=0;long*q=0;return p-q;}',
    'mul_ptr':
        'int f(void){int*p=0;return p*2;}',
    'cmp_ptr_int':
        'int f(void){int*p=0;return p==1;}',
    'rel_ptr_types':
        'int f(void){int*p=0;long*q=0;return p<q;}',
    'add_void':
        'int f(void){void*p=0;return p+1!=0;}',
    'cast_struct':
        'struct s{int a;};int f(int x){struct s t;t=(struct s)x;return 0;}',
    'cast_to_array':
        'int f(void){return (int[2])0;}',
    'cast_ptr_float':
        'int f(void){int*p=0;return (double)p>0;}',
    'cond_types':
        'int f(void){int*p=0;struct s{int a;}t;return 1?p:t;}',
    'not_struct':
        'struct s{int a;};int f(struct s x){return !x;}',
    'redecl_type':
        'int a;long a;',
    'redef':
        'int a=1;int a=2;',
    'redef_func':
        'int f(void){return 0;}int f(void){return 1;}',
    'redecl_local':
        'int f(void){int a;int a;return 0;}',
    'static_after_extern':
        'int a;static int a;',
    'param_redecl':
        'int f(int a){int a;return a;}',
    'dup_param':
        'int f(int a,int a){return a;}',
    'dup_member':
        'struct s{int a;int a;};',
    'dup_enum':
        'enum{A,A};',
    'redef_struct':
        'struct s{int a;};struct s{int a;};',
    'tag_mismatch':
        'struct s{int a;};union s x;',
    'array_neg':
        'int a[-1];',
    'array_zero':
        'int a[0];',
    'array_float':
        'int a[1.5];',
    'array_nonconst':
        'int f(void){int n=2;int a[n];return 0;}',
    'array_func':
        'int a[2](void);',
    'func_ret_array':
        'int f(void)[2];',
    'func_ret_func':
        'int f(void)(void);',
    'array_void':
        'void a[2];',
    'array_incomplete':
        'int a[2][];',
    'void_var':
        'void x;',
    'incomplete_var':
        'int f(void){struct s x;return 0;}',
    'void_param':
        'int f(int a,void){return 0;}',
    'func_member':
        'struct s{int f(void);};',
    'incomplete_member':
        'struct s{struct t x;};',
    'empty_struct':
        'struct s{};',
    'bf_width':
        'struct s{int a:17;};',
    'bf_neg':
        'struct s{int a:-1;};',
    'bf_zero_named':
        'struct s{int a:0;};',
    'bf_type':
        'struct s{float a:3;};',
    'bf_ptr':
        'struct s{int *a:3;};',
    'too_many_init':
        'int a[2]={1,2,3};',
    'too_many_scalar':
        'int a={1,2};',
    'init_nonconst':
        'int g;int a=g;',
    'init_nonconst_auto':
        'int f(void){int n=1;int a[2]={n,1};return a[0];}',
    'init_string_long':
        'char a[2]="abc";',
    'init_extern_local':
        'int f(void){extern int a=1;return a;}',
    'init_type':
        'int *p=1.5;',
    'init_struct_scalar':
        'struct s{int a;}x=1;',
    'two_storage':
        'static extern int a;',
    'two_types':
        'int long float a;',
    'signed_unsigned':
        'signed unsigned a;',
    'unsigned_float':
        'unsigned float a;',
    'long_long':
        'long long a;',
    'short_double':
        'short double a;',
    'reg_file':
        'register int a;',
    'auto_file':
        'auto int a;',
    'typedef_init':
        'typedef int t=1;',
    'static_param':
        'int f(static int a){return a;}',
    'ret_void_val':
        'void f(void){return 1;}',
    'ret_struct':
        'struct s{int a;};int f(struct s x){return x;}',
    'ret_ptr':
        'int*f(void){return 1;}',
    'unnamed_param':
        'int f(int){return 0;}',
    'kr_undeclared':
        'int f(a)int a,b;{return a;}',
    'empty_decl':
        'int;',
    'missing_paren':
        'int f(void){return (1;}',
    'unbalanced':
        'int f(void){return 0;',
    'stray':
        'int a;}',
    'bad_token':
        'int f(void){return 1 @ 2;}',
    'missing_expr':
        'int f(void){return 1+;}',
    'else_alone':
        'int f(void){else return 1;return 0;}',
    'mixed_decl':
        'int f(void){int a;a=1;int b;return a;}',
    'for_decl':
        'int f(void){for(int i=0;i<1;i++);return 0;}',
    'cpp_comment':
        'int a; // x',
    'compound_lit':
        'int f(void){return (int){1};}',
    'desig_init':
        'int a[2]={[1]=1};',
    'trailing_enum':
        'enum{A,};',
    'vla':
        'int f(int n){int a[n];return 0;}',
    'flex':
        'struct s{int a;int b[];};',
    'inline_kw':
        'inline int f(void){return 0;}',
    'char_empty':
        "int f(void){return '';}",
    'str_unterm':
        'char*a="abc;\n',
    'char_unterm':
        "int f(void){return 'a;}",
    'bad_escape':
        "char a='\\q';",
    'hex_escape_range':
        "char a='\\x12345';",
    'bad_octal':
        'int a=089;',
    'int_suffix':
        'int a=1x;',
    'big_int':
        'long a=99999999999;',
    'big_double':
        'double a=1e999;',
    'hex_empty':
        'int a=0x;',
    'pp_error':
        '#error x\n',
    'pp_unknown':
        '#foo\n',
    'pp_if_unterm':
        '#if 1\nint a;',
    'pp_endif':
        '#endif\n',
    'pp_else2':
        '#if 1\n#else\n#else\n#endif\n',
    'pp_include':
        '#include "nonexistent.h"\n',
    'pp_redefine':
        '#define A 1\n#define A 2\nint a;',
    'pp_args_few':
        '#define M(a,b) a\nint a=M(1);',
    'pp_args_many':
        '#define M(a) a\nint a=M(1,2);',
    'pp_paste_edge':
        '#define M(a) ##a\nint a;',
    'pp_hash':
        '#define M(a) #b\nint a;',
    'pp_dup_param':
        '#define M(a,a) a\nint a;',
    'pp_if_expr':
        '#if 1+\n#endif\nint a;',
    'pp_if_float':
        '#if 1.0\n#endif\nint a;',
    'pp_defined':
        '#define defined 1\nint a;',
    'pp_undef_file':
        '#undef __FILE__\nint a;',
    'pp_unterm_args':
        '#define M(a) a\nint a=M(1;',
    'pp_line':
        '#line x\nint a;',
    'comment_unterm':
        'int a; /* x',
    'void_expr_use':
        'void g(void);int f(void){return g();}',
    'void_arith':
        'void g(void);int f(void){int x;x=g()+1;return x;}',
    'struct_eq':
        'struct s{int a;};int f(struct s x,struct s y){return x==y;}',
    'subscript':
        'int f(void){int x=0;return x[1];}',
    'subscript_float':
        'int f(void){int a[3];return a[1.0];}',
    'enum_nonconst':
        'int x;enum{A=x};',
    'enum_range':
        'enum{A=70000};',
    'label_end':
        'int f(void){return 0;l:}}',
    'typedef_as_var':
        'typedef int t;int f(void){return t;}',
    'conflict_proto':
        'int f(int);int f(long a){return 0;}',
    'kr_vararg':
        'int f(...){return 0;}',
    'main_goto_into':
        'int f(void){goto a;return 0;}',
}

# Must compile in strict C89 mode.
VALID = {
    'kr':
        'int f(a,b)int a;char b;{return a+b;}',
    'implicit_call':
        'int f(void){return g(1);}',
    'implicit_int':
        'f(){return 0;}',
    'tentative':
        'int a;int a;int a=3;',
    'str_concat':
        'char a[]="ab" "cd";char b[sizeof(a)==5?1:-1];',
    'char_exact':
        'char a[2]="ab";',
    'trigraph':
        'char a[]="??(";int b??(2??);char c[sizeof(a)==2?1:-1];',
    'splice':
        'int a\\\nb=1;int c;int d;',
    'enum_neg':
        'enum{A=-3,B};int a[B+3];',
    'nested_fnptr':
        'int(*(*f)(int(*)(void)))[3];',
    'sizeof_expr':
        'int a[sizeof(int)*2];',
    'volatile_const':
        'extern const volatile int a;',
    'struct_self':
        'struct s{struct s*n;};',
    'unnamed_bf':
        'struct s{unsigned a:3;unsigned:2;int:0;int b:16;};',
    'proto_old':
        'int f();int f(int a){return a;}',
    'addr_const':
        'int a[3];int*p=&a[2];int*q=a+1;',
    'null_fn':
        'int(*f)(void)=(void*)0;int(*g)(void)=0;',
    'std':
        '#if __STDC__!=1\n#error a\n#endif\n#ifdef __STDC_VERSION__\n#error b\n#endif\n#if __LINE__!=7\n#error c\n#endif\nchar a[]=__FILE__ __DATE__ __TIME__;char b[sizeof(__DATE__)==12&&sizeof(__TIME__)==9?1:-1];',
    'names':
        'int inline;int restrict_;int restrict;int _Bool_;',
    'empty_stmt':
        'int f(void){;;{}return 0;}',
    'void_cast':
        'int f(int a){(void)a;return 0;}',
    'comma':
        'int f(int a){return a++,a;}',
    'cond_void':
        'void g(void);void f(int a){a?g():g();}',
    'cond_null':
        'int*f(int a,int*p){return a?p:0;}',
    'ptr_void':
        'int*f(void*p){return p;}',
    'qual_add':
        'const int*f(int*p){return p;}',
    'ld_str':
        'int a=sizeof L"ab";int b=L\'a\';',
    'pp_stuff':
        '#define S(x) #x\n#define X(x) S(x)\n#define C(a,b) a##b\n#define N 12\nchar a[]=X(N) S("q\\n");int C(x,y);int z=sizeof(xy);\n#pragma foo\n#\n#line 100 "abc.c"\n#if __LINE__!=100\n#error x\n#endif\n#if defined N && defined(S) && !defined ZZ && (\'a\'==97) && -1<0u-0u+0 || 1\nint ok;\n#endif\n#if 0\n#elif N==12\nint ok2;\n#else\n#error y\n#endif',
    'headers':
        '#include <limits.h>\n#include <float.h>\n#include <stddef.h>\n#include <stdarg.h>\n#include <limits.h>\n#include <float.h>\n#include <stddef.h>\n#include <stdarg.h>\n#if INT_MAX!=32767||INT_MIN+INT_MAX!=-1||UINT_MAX!=65535||LONG_MAX!=2147483647||LONG_MIN+LONG_MAX!=-1||ULONG_MAX!=4294967295||CHAR_BIT!=16||FLT_RADIX!=2||DBL_DIG!=15||DBL_MIN_EXP!=-1021\n#error x\n#endif\nstruct s{char a;int b;double c;long d;};int o[offsetof(struct s,d)==6?1:-1];size_t a;ptrdiff_t b;wchar_t c;int*p=NULL;int(*q)(void)=NULL;',
    'inner_scope':
        'typedef int t;int f(void){int t=1;{struct t{int t;}x;x.t=t;return x.t;}}',
    'long_dbl':
        'long double a=1.5L;float b=1e3f;double c=.5e-3;',
    'auto_struct_init':
        'struct s{int a,b;};struct s g(void);int f(void){struct s x=g();return x.a;}',
    'switch_long':
        'int f(long x){switch(x){case 70000L:return 1;}return 0;}',
    'array_param':
        'int f(int a[],int g(void),const char*const*p){return a[0]+g();}',
    'dangling':
        'int f(int a){if(a)if(a>1)return 1;else return 2;return 3;}',
    'noproto_ret':
        'f(a){return a;}',
}

# name: (value main() must return, program)
SEMANTICS = {
    'offsetof': (681,
        '#include <stddef.h>\nstruct s{char a;struct{int x;long y[3];}b;double d;};union u{int a;struct{int p,q;}r;};int main(void){return offsetof(struct s,b.y[2])*100+offsetof(struct s,d)*10+offsetof(union u,r.q);}'),
    'widechar': (4111,
        '#include <stddef.h>\nwchar_t w[]=L"ab\\xFFFE";int main(void){const wchar_t*p=L"xy";return sizeof(w)*1000+(w[2]==65534U)*100+(p[1]==\'y\')*10+(L\'\\xFFFF\'==65535U);}'),
    'esc16': (31,
        'char s[]="\\x1234\\377";int main(void){return (s[0]==0x1234)+2*(s[1]==255)+4*(\'\\x1234\'==0x1234)+8*(\'\\377\'==255)+16*(\'\\xFFFF\'==-1);}'),
    'multich': (7,
        "int main(void){return ('AB'==0x4142)+2*('ABC'==0x4243)+4*(sizeof('AB')==1);}"),
    'shifttype': (7,
        'long x;int main(void){x=(65535U<<1L)>>1L;return (x==32767L)+2*(sizeof(1<<2L)==1)+4*((1U<<15L)>0);}'),
    'consttype': (61,
        'int main(void){return (3000000000>0)+2*(-1<3000000000)+4*(40000>0)+8*(sizeof(40000)==2)+16*(sizeof(0x8000)==1)+32*(0xFFFF>0);}'),
    'fltparam_kr': (7,
        'float f(a,b)float a;char b;{return a+b;}int main(void){return (int)(f(1.5f,2)*2);}'),
    'dblret': (5040,
        'double g(int n){return n<2?1.0:n*g(n-1);}int main(void){return (int)g(7);}'),
    'dblarg': (8,
        'double f(int a,double b,float c,long d){return a+b*c-d;}int main(void){double(*p)(int,double,float,long)=f;return (int)p(1,2.5,4.0f,3L);}'),
    'vaflt': (28,
        '#include <stdarg.h>\ndouble sum(int n,...){va_list a;double s=0;va_start(a,n);while(n--)s+=va_arg(a,double);va_end(a);return s;}int main(void){float f=1.25f;return (int)(sum(3,f,2.5,3.25)*4);}'),
    'dblstruct': (205,
        'struct p{double x,y;};struct p add(struct p a,struct p b){a.x+=b.x;a.y+=b.y;return a;}int main(void){static struct p a={1.5,2.5};struct p b={0.25,0.5},c;c=add(a,b);return (int)(c.x*100+c.y*10);}'),
    'dblarr': (29,
        'double m[2][2]={{1,2},{3,4}};int main(void){double t=0;int i,j;for(i=0;i<2;i++)for(j=0;j<2;j++)t+=m[i][j]*m[j][i];return (int)t;}'),
    'fltinc': (31,
        'int main(void){float f=0.5f;double d=9;f++;--d;d-=f++;return (int)(f*10+d);}'),
    'fltcond': (63,
        'int main(void){double z=0.0,n=-0.0,t=0.1;return !z+2*!n+4*(t?1:0)+8*(t&&!z)+16*(z==n)+32*(1/n<0);}'),
    'nan': (39,
        'int main(void){double z=0,n=z/z;int r=0;if(n!=n)r|=1;if(!(n<1))r|=2;if(!(n>=1))r|=4;if(n==n)r|=8;while(n<1){r|=16;break;}if(!(n<1)&&!(n>1))r|=32;return r;}'),
    'fltconst': (127,
        '#include <float.h>\nstatic double a=1.0/3.0;static float b=16777217.0f,e=FLT_EPSILON;int main(void){double x=1,y=3;float o=1;return (a==x/y)+2*(b==16777216.0f)+4*((float)(o+e)!=o)+8*((float)(o+e/2)==o)+16*(DBL_MAX*2>DBL_MAX)+32*(DBL_MIN/2>0)+64*(1+DBL_EPSILON!=1);}'),
    'ulflt': (31,
        'int main(void){unsigned long u=4000000000UL;float f=u;double d=u;long l=-5;d=d+l;return (f==4e9f)+2*(d==3999999995.0)+4*((unsigned long)d==3999999995UL)+8*((int)-2.9==-2)+16*((unsigned)65535.9==65535U);}'),
    'fltloop': (48,
        'int main(void){float f;int n=0;double lim=2.0;for(f=0;f<lim;f+=0.25f)n++;for(f=1;f<=10;f*=2)n+=10;return n;}'),
    'bitfields': (63,
        'struct b{unsigned a:3;int b:5;unsigned:0;unsigned c:16;int d:1;unsigned:3;unsigned e:4;}x;int main(void){x.a=9;x.b=-3;x.c=40000U;x.d=-1;x.e=15;x.e+=2;return (x.a==1)+2*(x.b==-3)+4*(x.c==40000U)+8*(x.d==-1)+16*(x.e==1)+32*(sizeof x==3);}'),
    'union': (3,
        'union u{int a[2];long l;float f;}v={{0,0x3f80}};int main(void){return (v.f==1.0f)+2*(v.l==0x3f800000L);}'),
    'goto': (33,
        'int main(void){int i=0;goto b;a:i+=10;if(i>25)goto c;b:i++;goto a;c:return i;}'),
    'switch': (3229,
        'int f(long x){int r=0;switch(x){case -1:r++;case 70000L:r+=2;break;default:r=9;case 5:r+=10;}return r;}int main(void){return f(-1)*1000+f(70000L)*100+f(5)+f(6);}'),
    'fnptr': (11,
        'int a(int x){return x+1;}int(*g(int n))(int){return n?a:0;}int main(void){int(*z)(int)=(void*)0;return (g(1)==a)+2*(g(0)==z)+4*(*g(1))(1)+(z?100:0);}'),
    'constptr': (212,
        'const char*const t[]={"zero","one"};int main(void){const char*const*p=t;return p[1][2]+*(*t+3);}'),
    'scopes': (121,
        'int x=1;int main(void){int r=x;{int x=2;r=r*10+x;{extern int x;r=r*10+x;}}return r;}'),
    'extfn': (147,
        'static int s=4;int y=3;int main(void){int s=9,y=1;{extern int s,y;extern int g(int);y+=s;s=y;y=g(s)*10;return y+s;}}int g(int a){extern int y;y++;return a+s;}'),
    'condlong': (7,
        'int main(void){int i=-1;return (sizeof(0?1.0:1)==4)+2*((1?i:0U)>0)+4*(sizeof(0?1L:(char)1)==2);}'),
    'krmix': (2571,
        'double f(i,x,l,y,c)int i;float x,y;long l;char c;{return i*1000+x*100+l*10+y+c;}int main(void){float q=2.5f;return (int)(2*f(1,q,3L,4.5f,1));}'),
    'static_init': (7,
        'int*f(void){static int n=5;n++;return &n;}int main(void){f();return *f();}'),
    'longswitch': (123,
        'typedef enum{A=-1,B,C}E;int main(void){E e;int n=0;for(e=A;e<=C;e++)n=n*10+e+2;return n;}'),
    'ptrcmp': (53,
        'int a[5];int main(void){int*p=a,*e=a+5;int n=0;while(p!=e){n+=(p<e);p++;}return n*10+(int)(e-a)+(&a[2]-&a[4]);}'),
    'charcmp': (31,
        "int main(void){char c=-1;signed char s=c;unsigned char u=c;return (c<0)+2*(s==-1)+4*(u==65535U)+8*(sizeof(char)==1)+16*('a'+1=='b');}"),
    'agginit': (569,
        'struct s{int a[2];struct{int b;char*c;}d[2];int e;}t={{1,2},{{3,"x"},{4}},5},v={1,2,3,"y",4,0,6};int main(void){return t.e*100+v.e*10+t.d[1].b+v.d[1].b+(t.d[1].c==0);}'),
    'autoagg': (33,
        'int main(void){int i=3;struct{int a,b;}s={1};int m[2][3]={{1},{2,3}};char q[3]="ab";return s.b+m[0][2]*7+m[1][1]*10+q[2]+i;}'),
    'commaop': (24,
        'int main(void){int a=1,b=(a++,a*2);return a*10+b;}'),
    'condtype': (2,
        'int main(void){int i=-1;unsigned u=1;long l=i<(1?i:u);return (int)l+2*(sizeof(1?i:2L)==2);}'),
    'negshift': (15,
        'int main(void){int a=-9;long b=-70000L;return (a>>1==-5)+2*((b>>4)==-4375L)+4*(a/2==-4)+8*(a%2==-1);}'),
    'recstruct': (6,
        'struct n{int v;struct n*l,*r;};int sum(struct n*p){return p?p->v+sum(p->l)+sum(p->r):0;}int main(void){struct n a={1,0,0},b={2,0,0},c={3,0,0};c.l=&a;c.r=&b;return sum(&c);}'),
    'volatile': (6,
        'int main(void){volatile int v=3;const volatile int*p=&v;v=v+*p;return v;}'),
    'register': (45,
        'int main(void){register int i,s=0;for(i=0;i<10;i++)s+=i;return s;}'),
    'trigraph': (6,
        'int main(void)??<int a??(2??)=??<1,2??>;return a??(1??)??!4;??>'),
    'cse_convert': (3,
        'int v=-1;int main(void){int i=v;long a=(long)i;long b=(long)(unsigned)i;return (a==-1L)+2*(b==65535L);}'),
    'slot_local': (7,
        'int main(void){int x,*p,**pp;x=7;p=&x;pp=&p;return **pp;}'),
    'slot_blocks': (87,
        'volatile int v=1;int main(void){int x,*p,s=0,i;x=7;p=&x;for(i=0;i<3;i++){int a,*q=&a;a=v;if(v)s+=*q;}{int b,*r=&b;b=5;if(v)s+=*r;}return s*10+*p;}'),
}


def translation_limits(directory):
    """Programs at the minimum limits of C89 2.2.4.1, with main()'s result."""
    for i in range(1, 9):
        text = f'#include "inc{i + 1}.h"\n' if i < 8 else "int deep = 8;\n"
        (directory / f"inc{i}.h").write_text(text)
    numbers = ",".join(map(str, range(31)))
    params = ",".join(f"a{i}" for i in range(31))
    total = "+".join(f"a{i}" for i in range(31))
    main = "int main(void){return "
    return {
        "nested_blocks": (1, "int main(void){int x=0;" + "if(x==0){" * 15
                          + "x=1;" + "}" * 15 + "return x;}"),
        "nested_loops": (3, "int main(void){int x=0;" + "while(x<3)" * 15
                         + "x++;return x;}"),
        "nested_conditionals": (5, "#if 1\n" * 8 + "int a=5;\n"
                                + "#endif\n" * 8 + main + "a;}"),
        "declarators": (6, "int ************p;int a" + "[1]" * 12 + "={6};"
                        + main + "a" + "[0]" * 12 + ";}"),
        "nested_declarators": (7, "int " + "(" * 31 + "a" + ")" * 31 + "=7;"
                               + main + "a;}"),
        "nested_expressions": (8, main + "(" * 32 + "8" + ")" * 32 + ";}"),
        "external_identifiers": (510, "".join(
            f"int e{i:03d}={i};\n" for i in range(510)) + main
            + "e509+e001;}"),
        "block_identifiers": (8001, "int main(void){" + "".join(
            f"int v{i}={i};" for i in range(127)) + "return "
            + "+".join(f"v{i}" for i in range(127)) + ";}"),
        "macros": (1023, "\n".join(
            f"#define M{i} {i}" for i in range(1024)) + "\n" + main
            + "M1023;}"),
        "parameters": (465, "int f(" + ",".join(
            f"int a{i}" for i in range(31)) + "){return " + total + ";}"
            + main + "f(" + numbers + ");}"),
        "macro_parameters": (465, f"#define M({params}) {total}\n" + main
                             + f"M({numbers});}}"),
        "source_line": (240, main + "+".join("1" * 240) + ";}"),
        "string_literal": (510, 'char a[]="' + "x" * 509 + '";' + main
                           + "sizeof(a);}"),
        "case_labels": (768, "int f(int x){switch(x){" + "".join(
            f"case {i}:return {i * 3};" for i in range(257))
            + "}return 0;}" + main + "f(256);}"),
        "members": (9, "struct s{" + "".join(
            f"int m{i};" for i in range(127)) + "}x;"
            + "int main(void){x.m126=9;return x.m126+x.m125;}"),
        "enumerators": (126, "enum e{" + ",".join(
            f"E{i}" for i in range(127)) + "};" + main + "E126;}"),
        "nested_structs": (4, "".join(
            f"struct s{i}{{" for i in range(15)) + "int a;" + "".join(
            f"}}m{i};" for i in range(15))
            + "int main(void){m14" + "".join(
                f".m{i}" for i in range(13, -1, -1)) + ".a=4;return m14"
            + "".join(f".m{i}" for i in range(13, -1, -1)) + ".a;}"),
        "significant_characters": (12, f"static int {'a' * 30}1=1;static int "
                                   f"{'a' * 30}2=2;" + main
                                   + f"{'a' * 30}1*10+{'a' * 30}2;}}"),
        "nested_includes": (8, '#include "inc1.h"\n' + main + "deep;}"),
    }


FOLDING = {"int": (-300, 7, -1, -32768, 5), "unsigned": (7, 65236, 40000, 3),
           "long": (-300, 7, 100000), "unsigned long": (7, 4294967295, 65535)}


def convert(value, name):
    """value as the target's integer type"""
    bits = 32 if "long" in name else 16
    value &= (1 << bits) - 1
    signed = "unsigned" not in name
    return value - (1 << bits) if signed and value >> (bits - 1) else value


def folding_cases():
    """(value, C condition that is true if the expression is wrong)"""
    def literal(name, value):
        text = f"{value}L" if value >= 0 else f"(-{-value - 1}L-1)"
        return f"({name}){text}" if value < 2**31 else f"{value}UL"

    for left, right in itertools.product(FOLDING, FOLDING):
        both = {left, right}
        common = ("unsigned long" if "unsigned long" in both else
                  "long" if "long" in both else
                  "unsigned" if "unsigned" in both else "int")
        for a, b in itertools.product(FOLDING[left], FOLDING[right]):
            x, y = convert(a, common), convert(b, common)
            quotient = abs(x) // abs(y) * (1 if (x < 0) == (y < 0) else -1)
            results = {"/": quotient, "%": x - quotient * y, "<": x < y,
                       ">=": x >= y, "==": x == y, "-": x - y, "|": x | y}
            for operator, value in results.items():
                if "unsigned" not in common and convert(value, common) != value:
                    continue        # overflow
                value = convert(int(value), common)
                yield value, (f"({literal(left, a)} {operator} "
                              f"{literal(right, b)}) != {literal(common, value)}")


class C89Tests(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.work = Path(scratch.name)

    def compile(self, name, source, *options, link=True):
        path = self.work / f"{name}.c"
        rom = self.work / f"{name}{''.join(options)}.out"
        # Other levels may be reading it now: replace it, never empty it.
        new = rom.with_suffix(".new")
        new.write_text(source + "\n")
        new.replace(path)
        result = subprocess.run(
            [str(HACK_CC), "--std=c89", *options, *([] if link else ["-c"]),
             str(path), "-o", str(rom)], capture_output=True, text=True)
        return result, rom

    def run_program(self, name, source, option):
        result, rom = self.compile(name, source, option)
        if result.returncode:
            return result.stderr
        result = subprocess.run(
            [str(HACKEMU), "-n", "20000000", "-d", "R13", str(rom)],
            capture_output=True, text=True)
        match = re.search(r"RAM\[\s*13\]\s*=\s*(-?\d+)", result.stdout)
        if result.returncode or not match:  # 0: the program halted
            return result.stdout + result.stderr
        return int(match.group(1)) & 0xFFFF

    def check_programs(self, programs):
        jobs = [(name, level) for name in programs
                for level in ("-O0", "-O1", "-O2", "-Os")]
        with cf.ThreadPoolExecutor(JOBS) as pool:
            results = pool.map(
                lambda job: self.run_program(job[0], programs[job[0]][1],
                                             job[1]), jobs)
        for (name, level), got in zip(jobs, results):
            with self.subTest(program=name, level=level):
                self.assertEqual(got, programs[name][0] & 0xFFFF)

    def compile_all(self, programs):
        with cf.ThreadPoolExecutor(JOBS) as pool:
            results = pool.map(lambda name: self.compile(
                name, programs[name], link=False)[0], programs)
        return zip(programs, results)

    def test_required_diagnostics(self):
        for name, result in self.compile_all(VIOLATIONS):
            with self.subTest(violation=name):
                self.assertRegex(result.stderr,
                                 r"(?m)(^|:\d+: )(warning|error)"
                                 r"|unexpected end of file")
                self.assertNotRegex(result.stderr,
                                    "(internal|compiler) error")

    def test_valid_constructs(self):
        for name, result in self.compile_all(VALID):
            with self.subTest(program=name):
                self.assertEqual(result.returncode, 0, result.stderr)

    def test_semantics(self):
        self.check_programs(SEMANTICS)

    def test_lost_qualifiers(self):
        declarations = (
            "static const unsigned a[2][3] = {{1}}, d[3] = {1};\n"
            "static const char *s; static char *m; static int c;\n"
            "struct S { const char *n; struct S *next; };\n"
            "static struct S *sp; static const struct S *cs;\n"
            "typedef const char *T; typedef char *P; static T t;\n"
            "static const P cp = 0; static const P *pcp = &cp;\n"
            "static const char *const *pp; static const volatile int *cv;\n"
            "static const char *rc(void) { return s; }\n"
            "static T rt(void) { return s; }\n"
            "static void f(const unsigned *p) {}\n"
            "static void g(unsigned *p) {}\n"
            "static void w(const char *p) {}\n"
            "int main(void) { const unsigned *p = d; unsigned *u = 0;\n")
        fine = ("f(d)", "f(a[0])", "f(c ? d : d + 1)", "f(c ? u : d)", "w(m)",
                "c = *s++", "s = s++, s", "s = rc()", "s = cs->n", "cs = sp",
                "sp = cs->next", "s = *pp++", "t = s", "s = t", "s = rt()",
                "m = cp", "*cp = 1", "m = *pcp", "cv = &c", "sp->n = s",
                "m = (char *)s", "g(u)")
        bad = ("g(p)", "g(p++)", "g(c ? u : p)", "m = s", "m = s + 1",
               "m = rc()", "m = cs->n", "sp = cs", "m = *pp", "m = t",
               "m = rt()", "m = &s[2]")
        for level in ("-mO0", "-mO1"):
            for statement in fine + bad:
                with self.subTest(statement=statement, level=level):
                    messages = subprocess.run(
                        [str(Path(__file__).resolve().parents[2] /
                             "compiler" / "hack-ccom"), "-std=c89", level, "-"],
                        input=f"{declarations}{statement}; return 0; }}\n",
                        capture_output=True, text=True).stderr
                    self.assertEqual("loses qualifiers" in messages,
                                     statement in bad, messages)

    def test_members_of_qualified_structs(self):
        declarations = (
            "struct T { int x; int c[3]; };\n"
            "struct S { int a[2]; int m[2][3]; int i; char *n; struct T t;\n"
            "int b : 3; struct S *next; }; static const struct S cs = {{1}};\n"
            "static struct S s; static const struct S *cp = &cs;\n"
            "static struct S *p; static int *ip, g; static const int *cip;\n"
            "static char **qq; static char *const *cqq;\n"
            "static volatile struct S vs; static struct T *tp;\n"
            "struct C { const int a; int b; }; static struct C x, y;\n"
            "struct D { struct C c[2]; }; static struct D d, e;\n"
            "int main(void) { ")
        fine = ("cip = cp->a", "cip = &cp->i", "cqq = &cp->n", "p = cp->next",
                "ip = s.a", "cip = cp->t.c", "g = cp->b", "*cp->n = 1",
                "vs.a[1] = 2", "ip = p->m[1]", "cip = cp->m[1]",
                "p->t = cp->t", "s = cs", "cp->next->i = 1", "x.b = 1")
        lost = ("ip = cp->a", "ip = &cp->a[1]", "ip = cs.a", "ip = &cp->i",
                "qq = &cp->n", "tp = &cp->t", "ip = cp->t.c",
                "ip = cp->m[1]", "ip = vs.a")
        const = ("cp->i = 1", "cs.a[0] = 1", "cp->t.x = 2", "cs.b++",
                 "cs = s", "cp->m[1][1] = 2", "x = y", "d = e")
        for statement in fine + lost + const:
            with self.subTest(statement=statement):
                messages = subprocess.run(
                    [str(Path(__file__).resolve().parents[2] / "compiler" /
                         "hack-ccom"), "-std=c89", "-"],
                    input=f"{declarations}{statement}; return 0; }}\n",
                    capture_output=True, text=True).stderr
                self.assertEqual(
                    ("loses qualifiers" in messages,
                     "error: assignment to a" in messages),
                    (statement in lost, statement in const), messages)

    def test_regressions(self):
        self.check_programs({
            name: (want, (HERE / "regress" / f"{name}.c").read_text())
            for name, want in (("reload", 3), ("member", 16))})

    def test_constant_folding_uses_the_common_type(self):
        cases = [text for _, text in folding_cases()]
        chunks = [cases[i:i + 60] for i in range(0, len(cases), 60)]
        programs = {}
        for number, chunk in enumerate(chunks):
            tests = "".join(f"if ({text}) return {i};\n"
                            for i, text in enumerate(chunk, 1))
            programs[f"fold{number}"] = (0, f"int main(void) {{\n{tests}"
                                            "return 0; }\n")
        with cf.ThreadPoolExecutor(JOBS) as pool:
            results = pool.map(lambda name: self.run_program(
                name, programs[name][1], "-O0"), programs)
        for chunk, got in zip(chunks, results):
            self.assertEqual(got, 0, chunk[got - 1] if isinstance(got, int)
                             else got)

    def test_translation_limits(self):
        self.check_programs(translation_limits(self.work))

    def test_floating_point_matches_ieee_hardware(self):
        host = self.work / "host"
        subprocess.run(
            ["gcc", "-O1", "-ffp-contract=off", "-I", str(emulator.DIRECTORY),
             str(HERE / "float" / "host.c"), str(emulator.DIRECTORY / "hack.c"),
             "-o", str(host)], check=True)
        source = (HERE / "float" / "target.c").read_text()
        for level in ("-O0", "-O1", "-O2", "-Os"):
            result, rom = self.compile("target", source, level)
            self.assertEqual(result.returncode, 0, result.stderr)
            result = subprocess.run([str(host), str(rom), "1" + level[2], "8"],
                                    capture_output=True, text=True)
            with self.subTest(level=level):
                self.assertEqual(result.returncode, 0, result.stdout)


if __name__ == "__main__":
    unittest.main()
