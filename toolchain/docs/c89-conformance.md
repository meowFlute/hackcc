# C89 freestanding conformance profile

**Target:** Strict ANSI C89 / ISO/IEC 9899:1990 freestanding implementation.
**Status:** Implemented and tested as far as the tests below go; not certified.

This profile distinguishes:

1. the C89 language and freestanding-library requirements;
2. documented implementation-defined choices for the Hack target; and
3. supplemental Hack APIs, which are not hosted C library facilities.

## Conformance claim

No deviation from C89 for a freestanding implementation is known. That is a statement
about the project's own tests (see the end of this page); no independent conformance
suite has been run, so conformance is not claimed.

The strict profile is `hack-cc --std=c89`. See
[the implementation status](implementation-status.md) for what is tested and
the known gaps.
`long long` and arrays of variable size are outside C89: the strict C89 profile warns. Hack
extensions may be added separately, but must not be described as C89 features.

The target is freestanding. It does not claim a hosted C environment, standard
streams, files, processes, or full hosted library. `libhack` is supplemental;
see [its API contract](libhack-api.md).

## Required language and freestanding-library scope

The conforming mode must implement C89 syntax, constraints, semantics, and
required diagnostics, including (non-exhaustively):

- declarations, definitions, types, casts, qualifiers, integer/floating
  conversions, arrays, pointers, structs, unions, enums, bit-fields, and
  `sizeof`;
- prototypes and old-style function definitions, calls, recursion, variadic
  functions, `switch`, `goto`, labels, and all standard operators;
- static and automatic object initialization, linkage, storage duration, and
  the C89 preprocessor/translation phases;
- implementation-defined integer/floating behavior documented in
  [the ABI](hack-c89-abi.md).

The freestanding C89 headers are `<float.h>`, `<limits.h>`, `<stdarg.h>`, and
`<stddef.h>`. `libhack` uses custom headers rather than presenting incomplete
hosted `<stdlib.h>`, `<string.h>`, or `<stdio.h>` implementations.

The implementation must meet every C89 minimum translation limit and provide
the standard's required diagnostics for syntax and constraint violations.
In conforming C89 mode, `__STDC__` is defined as 1. Required predefined macros
such as `__FILE__`, `__LINE__`, `__DATE__`, and `__TIME__` must be supported.
`__STDC_VERSION__` is not a C89 macro and is not defined by the strict C89
profile.

## Target type and limit macros

`<stddef.h>` provides:

| Name | Target definition |
|---|---|
| `size_t` | `unsigned int`, 16 bits, size unit is one 16-bit word |
| `ptrdiff_t` | `int`, signed 16-bit word difference |
| `wchar_t` | `unsigned int`, 16 bits |
| `NULL` | Integer constant `0`, valid for both null data and function pointers |
| `offsetof(type, member)` | Word offset under the ABI layout rules |

The `NULL` macro is integer `0` so it converts directly to both null data and
null function pointers. Under C89, `(void *)0` is also a null pointer constant
and must convert to a null pointer of any pointer type, including a function
pointer. The compiler must implement that conversion even if the target uses
different encodings for data and function pointers.

`<limits.h>` values (the signed minimum macros must be defined using the
expressions shown, which are representable in strict C89):

| Macro | Value |
|---|---:|
| `CHAR_BIT` | 16 |
| `CHAR_MIN` | `(-32767 - 1)` |
| `CHAR_MAX` | 32767 |
| `SCHAR_MIN`, `SHRT_MIN`, `INT_MIN` | `(-32767 - 1)` |
| `SCHAR_MAX`, `SHRT_MAX`, `INT_MAX` | 32767 |
| `UCHAR_MAX`, `USHRT_MAX`, `UINT_MAX` | 65535 |
| `LONG_MIN` | `(-2147483647L - 1L)` |
| `LONG_MAX` | 2147483647 |
| `ULONG_MAX` | 4294967295 |
| `MB_LEN_MAX` | 1 |

`wchar_t` is provided by `<stddef.h>`, but `WCHAR_MIN` and `WCHAR_MAX` are not
part of this C89 profile; they were added after C89.

`<float.h>` values for binary32 `float` and binary64 `double`/`long double`:

| Macro | `float` | `double` | `long double` |
|---|---:|---:|---:|
| `*_MANT_DIG` | 24 | 53 | 53 |
| `*_DIG` | 6 | 15 | 15 |
| `*_MIN_EXP` | -125 | -1021 | -1021 |
| `*_MAX_EXP` | 128 | 1024 | 1024 |
| `*_MIN_10_EXP` | -37 | -307 | -307 |
| `*_MAX_10_EXP` | 38 | 308 | 308 |

`FLT_RADIX` is 2. C89 defines only `FLT_ROUNDS` (not `DBL_ROUNDS` or
`LDBL_ROUNDS`); it is 1 for the fixed round-to-nearest mode.

The corresponding `*_MIN`, `*_MAX`, and `*_EPSILON` macros must describe the
actual target values:

| Macro | Value |
|---|---|
| `FLT_MIN` | `2^-126` |
| `FLT_MAX` | `(2 - 2^-23) * 2^127` |
| `FLT_EPSILON` | `2^-23` |
| `DBL_MIN`, `LDBL_MIN` | `2^-1022` |
| `DBL_MAX`, `LDBL_MAX` | `(2 - 2^-52) * 2^1023` |
| `DBL_EPSILON`, `LDBL_EPSILON` | `2^-52` |

The implementation emits appropriate C89 decimal constants in the headers;
the mathematical forms above define their exact values. `FLT_ROUNDS == 1`
denotes round-to-nearest. No C99-only limit macros are required by this
profile.

## Implementation-defined choices

The chosen behavior is collected in the ABI document. Key choices include:

- signed plain `char`, two's-complement signed integers, and the stated type
  widths/ranks;
- low-bit two's-complement results for out-of-range conversions to signed
  integer types, with no signal;
- arithmetic right shift for negative signed operands and truncation-toward-zero
  signed division;
- ASCII basic execution/wide character sets and `MB_LEN_MAX == 1`;
- `enum` compatible with signed `int`; 16-bit, LSB-first, non-straddling
  bit-field allocation;
- data/function pointer widths and encodings;
- IEEE binary32/binary64 representations, nominal-type evaluation precision,
  round-to-nearest ties-to-even, canonical NaNs, and no exposed FP flags/traps.

Multi-character constants use the documented low-16-bit ASCII packing rule.
Floating-point representation and arithmetic behavior are documented
separately; the target's arithmetic profile is not a claim of full IEC 60559
exception-flag/trap conformance.

## C89 versus Hack extensions

The following are outside the hosted C89 library claim:

- `libhack` memory/string/allocator routines in `<libhack.h>`;
- screen, keyboard, text-console, and volatile MMIO APIs in `<hack.h>`;
- Hack-specific memory addresses, ROM/RAM limits, and halt behavior.

The target's startup entry is implementation-defined as `int main(void)`.
Startup initializes static storage, sets ABI registers, calls `main`, preserves
its return status in RAM[13], and halts. `main(int argc, char **argv)` is accepted as
well, with both 0. This does not imply hosted `exit`, streams, or files.

## Validation

What there is: `test_c89.py` (required diagnostics, valid constructs, translation
limits, semantics, floating point against the host), `test_compiler.py`,
`test_folding.py`, and the random programs of `fuzz/`. What a conformance claim would
need, by item:

1. Audit every operation of PCC's trees and every lowering path against
   the ABI. Unsupported standard operations must be implemented, not silently
   approximated.
2. Test integer promotions, signed/unsigned boundaries, shifts, conversions,
   pointer scaling, null function-pointer conversions (including `(void *)0`),
   arrays/aggregates, function and object relocations, variadics, recursion,
   and all return classes end-to-end through ROM execution.
   Differential tests must exclude undefined behavior, including signed
   overflow, invalid shift counts, invalid signed left shifts, division by zero,
   and signed division with an unrepresentable quotient. Test implementation-
   defined behavior, such as right-shifting a negative signed value, against the
   target's documented choice rather than assuming the host's choice.
3. Test 32-bit integer arithmetic against an independent host reference model,
   with C target-width and signedness rules modeled explicitly. Test
   binary32/binary64 constants and runtime arithmetic against a target-format
   reference model (or Berkeley TestFloat where practical), including
   subnormals, signed zero, infinity, NaN canonicalization, and conversion
   edges.
4. Test `<limits.h>` and `<float.h>` values against the backend representation.
5. Verify with tests that the C89 mode meets the minimum translation limits
   and required diagnostics, and supports required predefined macros and
   freestanding header declarations. Do not duplicate frontend diagnostics or
   translation-limit enforcement in `hack-cc`; the driver must still diagnose
   errors in its own responsibilities, such as linking and target resource
   limits.
6. Verify static-RAM/stack/heap collision rejection, `malloc` failure behavior,
   ROM overflow rejection, and no MMIO allocation.

Missing for a claim: an independent conformance suite, and a review of item 1 that
goes through every tree operation systematically instead of by random programs.
