# Hack C89 ABI — v0.1

- **Status:** Implemented by hackcc. Code that is linked together must follow it.
- **Language target:** Strict ANSI C89 / ISO/IEC 9899:1990, freestanding.
- **Machine:** nand2tetris Hack, 16-bit words, word-addressed data RAM, separate instruction ROM.
- **C byte:** 16 bits (`CHAR_BIT == 16`).

This document defines the C data and call ABI. `toolchain/tests/test_compiler.py`
tests most of it; known deviations would be in the
[implementation status](implementation-status.md). Section 10 tells what `-Os` does
differently within a program.

## 1. Machine and memory map

Hack has 32768 instruction words at ROM addresses 0 through 32767 and 24577
data words at RAM addresses 0 through 24576.

| RAM addresses | Target use |
|---|---|
| 0 | `SP`, the upward-growing stack pointer |
| 1 | `LCL`, not used by the compiler |
| 2–4 | Compiler temporaries, runtime-helper operands and results |
| 5–8 | Caller-saved register variables |
| 9 | Compiler temporary; high word of a two-word return |
| 10–12, 14, 15 | Callee-saved register variables |
| 13 | Compiler temporary; return value (low word) |
| 16–16383 | General C RAM: static objects, stack, and heap |
| 16384–24575 | Screen MMIO, 8192 words |
| 24576 | Read-only keyboard MMIO word |

RAM 0–15 are private ABI state, not C objects. C code that obtains a pointer to
one of these addresses through an implementation-defined conversion and
dereferences it has undefined behavior. The screen and keyboard are the only
MMIO objects exposed by `libhack`; all other invalid addresses are not C
objects.

The screen is 512 by 256 monochrome pixels, 32 words per row, with bit 0 the
leftmost pixel of a word. The keyboard word holds the current Hack keycode, or
zero while idle.

### Static data, stack, and heap

- Static objects occupy the contiguous half-open range
  `[16, static_end)`. `static_end` is one past the last allocated word; it is 16
  when there is no static storage. `.data` initializers and pointer relocations
  are materialized by startup code; `.bss` is zeroed before `main`.
- `SP` points to the next free stack word. Startup initializes it to
  `max(256, static_end)`. The stack grows upward.
- At least 256 words must be left for the stack (`MIN_STACK_WORDS` in
  `scripts/hack-cc`). The check at link time is:

  ```text
  SP_init = max(256, static_end)
  SP_init + MIN_STACK_WORDS <= 16384
  ```

  `hack-cc` rejects a program that fails it. This reserve is a minimum
  headroom, not a guarantee against arbitrary recursion or unbounded stack
  growth.
- The heap grows downward from the exclusive upper boundary 16384. Each block
  has one word with its size before it. `malloc` returns `NULL` rather than
  come closer than 256 words to the stack as it is at that moment. The stack may
  grow into the heap later; nothing checks that.
- Static data MUST NOT extend into screen MMIO. A static/link-time collision
  with MMIO is a build error. Stack exhaustion is undefined behavior.
- `malloc(0)` returns `NULL`; `free(NULL)` has no effect.
- A `size_t` value can represent sizes up to 65535 C bytes. Actual static,
  heap, and automatic objects still have to fit the physical RAM available to
  the program. Static allocation failures are link errors; allocation failure
  from `malloc` is reported by `NULL`; stack exhaustion is undefined behavior.

The general C addressable object space is RAM 16–16383. `libhack` additionally
defines the screen and keyboard MMIO objects. Screen/keyboard addresses are
never allocated to ordinary static, heap, or stack objects.

### ROM limit

All program instructions, including startup initialization and runtime helper
code, MUST fit ROM addresses 0–32767. The assembler/linker MUST reject ROM
overflow with a diagnostic; it MUST NOT truncate or wrap the image.

## 2. Register and clobber convention

`SP` has a dedicated role. The compiler does not use `LCL`; code that does must
restore it on return.
A caller that needs a caller-clobbered value after a call must save it.

| Slot | ABI role | Preserved by callee |
|---|---|---|
| RAM[0] | `SP`, next free stack word | balanced |
| RAM[1] | `LCL`, not used | yes |
| RAM[2..4] | Temporaries; private helper operands | no |
| RAM[5..8] | Register variables | no |
| RAM[9] | Temporary; high word of a two-word scalar return | no |
| RAM[10..12] | Register variables | **yes** |
| RAM[13] | One-word return, or low word of a two-word return | no |
| RAM[14..15] | Register variables | **yes** |

The words of a `long` or `float` variable are placed one by one: in any two of the
register variables, on the stack, or one here and one there. `double`, `long long`,
aggregates and variables whose address is taken are always in memory.

### Private helpers

Multiplication, division, variable shifts, most 32-bit arithmetic, block
copies and indirect calls use the assembly helpers in
`toolchain/runtime/hack_rt.s`. They take their return address in `D` and
operands in RAM[2..4] and RAM[9], and clobber only RAM[2..4], RAM[9] and
RAM[13]; register variables survive. That file documents each interface.

64-bit integers are computed in the accumulators of the floating-point code,
`__hack_v_fa` and `__hack_v_fb`: both operands are copied there, a helper is called,
and the result is in the first.

### Arrays of variable size

They are blocks of the heap, not of the stack, since `SP` must have a depth that is known
to the compiler. `__hack_vla(last, keep, size)` in `toolchain/runtime/vla.c` makes one;
each has the address of the one that the same call of the function made before. `keep` is
the innermost array still in scope where the declaration is: the newer ones are freed
first, so a loop does not fill the heap, however a turn of it ends. The function frees
all of them when it returns. If there is no memory, the program stops in an endless loop
there.

## 3. C types, representation, and `sizeof`

`sizeof` counts 16-bit C bytes, each one Hack word. Every type has one-word
alignment. Multiword values are little-endian by 16-bit word: word 0 is at the
lowest address. Integer types have no padding bits.

| Type | Size | Representation/range |
|---|---:|---|
| `char`, `signed char` | 1 | Signed two's complement, -32768..32767 |
| `unsigned char` | 1 | 0..65535 |
| `short`, `int` | 1 | Signed two's complement, -32768..32767 |
| `unsigned short`, `unsigned int` | 1 | 0..65535 |
| `long` | 2 | Signed two's complement, -2147483648..2147483647 |
| `unsigned long` | 2 | 0..4294967295 |
| `long long` | 4 | Signed two's complement, 64 bits; not in C89 |
| `unsigned long long` | 4 | 0..2^64 - 1; not in C89 |
| `float` | 2 | IEEE 754 binary32 |
| `double`, `long double` | 4 | IEEE 754 binary64; same representation |
| Object/data pointer | 1 | 16-bit RAM word address |
| Function pointer | 1 | Encoded 16-bit ROM address |
| `enum` | 1 | Compatible with signed `int` |
| `wchar_t` | 1 | `unsigned int`, 0..65535 |

`long double` has higher conversion rank than `double`, which has higher rank
than `float`, even though `double` and `long double` have identical
representations and precision.

### Integer ranks and promotions

Ranks are ordered `char`/`signed char`/`unsigned char` < `short`/`unsigned
short` < `int`/`unsigned int` < `long`/`unsigned long` <
`long long`/`unsigned long long`. Each signed type and
its corresponding unsigned type have the same rank; plain `char` has the rank
of `signed char`/`unsigned char`. The rank of `enum` is the rank of its
compatible `int` type.

Integer promotions follow C89:

- plain `char`, `signed char`, and `short` promote to `int`;
- `unsigned char` and `unsigned short` promote to `unsigned int`, because
  16-bit `int` cannot represent all values 0–65535;
- `enum` promotes to `int`;
- the default argument promotions convert `float` to `double`.

The ABI uses the standard C89 usual arithmetic conversions after promotion.

### Integer behavior

- Unsigned arithmetic is modulo `2^N` for the width of the unsigned type.
- Signed overflow is undefined behavior. The backend MUST NOT promise wrapping
  as the C89 profile's semantics.
- Converting an integer to a signed integer type that cannot represent its
  value is implementation-defined in C89. This target retains the low-width
  bits, interprets them as two's complement, and does not signal.
- Signed division truncates toward zero. Remainder satisfies
  `a == (a / b) * b + (a % b)`. Division by zero and an unrepresentable signed
  quotient are undefined behavior.
- Unsigned right shift is logical and equals division by `2^k`. Right shift of
  a negative signed value is implementation-defined; this target uses
  arithmetic, sign-extending shift.
- Shift counts below zero or greater than or equal to the promoted left
  operand width are undefined behavior.
- Left shift of an unsigned value is modulo the unsigned width. Left shift of
  a negative signed value is undefined. For nonnegative signed operands, if
  the shifted value is representable in the corresponding unsigned type, it
  is converted back to the signed type using the low-bit/two's-complement
  rule (for example, 16-bit `1 << 15` produces -32768). If it is not
  representable in the corresponding unsigned type, behavior is undefined.

### Character model

The execution character set for the basic characters is ASCII. `char` is
signed. `wchar_t` is `unsigned int`; the wide basic character set uses the same
ASCII values. `MB_LEN_MAX` is 1.

Single-character constants have their ASCII value. Multi-character constants
are implementation-defined by this target: shift the accumulated value left
by 8, OR the next ASCII code's low 8 bits, and retain the low 16 bits after
each character. Thus `'AB' == 0x4142` and `'ABC' == 0x4243`. The same rule is
used for wide multi-character constants if accepted by the front end.

## 4. Pointer model

### Data pointers

Data pointers contain the 16-bit RAM word address. `0x0000` is the null data
pointer and RAM[0] is reserved, so it is not a valid C object address. Integer
conversions involving valid data pointers preserve the address bits; all
general-RAM and MMIO addresses (0–24576) fit in signed 16-bit `int`.
Widening a data pointer value to `unsigned long` zero-extends the high word.
Invalid integer-derived addresses may be represented but are not dereferenceable
C objects.

Pointer arithmetic is in C bytes (16-bit words), scaled by the pointed-to
object's `sizeof`. It is defined only within one array object and one past its
end, as in C89. `ptrdiff_t` is signed 16-bit `int`; all physically realizable
general-RAM object differences fit.

RAM[0..15] are private ABI state. Ordinary C object pointers may refer to
RAM[16..16383]. Screen/keyboard pointers are available only for the
implementation-provided volatile MMIO objects described in
[`libhack-api.md`](libhack-api.md).

### Function pointers

Function pointers are distinct from data pointers and are not convertible to
`void *` in the supported Hack ABI. A ROM address `pc` in 0..32767 is encoded
as `pc + 1`; zero is the null function pointer. This allows ROM address 0 to
remain a valid function entry, and 32768 fits in an unsigned 16-bit word.
Indirect calls subtract 1 and jump to the decoded ROM address. Calling through
null or an invalid encoding is undefined behavior; in fact `__hack_icall` then
stays in an endless loop.

Function-pointer integer conversions are implementation-defined: conversion
to an integer exposes the encoded 16-bit value; conversion from an integer
uses its low 16 bits and decodes 0 as null and 1..32768 as ROM address
`value - 1`. Other encodings are invalid. Signed conversion follows the
two's-complement low-bit rule above.

Static function-pointer initializers use relocations that encode the resolved
ROM address plus one. Static data-pointer initializers use RAM address
relocations and constant word offsets.

## 5. Floating-point model

`float` is binary32; `double` and `long double` are binary64. `double` and
`long double` have the same storage and precision but remain distinct C types
with distinct ranks. Values are stored low 16-bit word first.

The target arithmetic profile is:

- round each operation to its semantic result type, with round-to-nearest,
  ties-to-even; do not retain excess intermediate precision;
- preserve subnormals and signed zero;
- support infinities and quiet NaNs;
- quiet signaling NaN encodings on use and canonicalize NaN results to the
  positive canonical pattern for the result width;
- expose no floating exception flags or traps;
- use IEEE-style comparisons: NaN is unordered (`==` false, `!=` true, all
  ordered comparisons false); positive and negative zero compare equal;
- use IEEE default results for invalid operations and division by zero, e.g.
  `0.0/0.0` and `Inf-Inf` produce canonical quiet NaN, while a finite nonzero
  value divided by signed zero produces signed infinity.

Canonical positive quiet-NaN patterns are binary32 `0x7FC00000` (words
`0x0000, 0x7FC0`) and binary64 `0x7FF8000000000000` (words
`0x0000, 0x0000, 0x0000, 0x7FF8`). Decimal floating constants and
compile-time folding use these target formats and the same rounding rule as
runtime operations.

One-word and two-word scalar returns use the return slots in section 2.
`float` uses the two-word convention. Four-word `double` and `long double`
results use a caller-allocated hidden result pointer. Floating arithmetic,
conversions and comparisons call the private helpers in
`toolchain/runtime/hack_rt.s` and `f_*.c`, which preserve the register
variables. Unary minus only inverts the sign bit, also for zeros and NaNs.

## 6. Object layout and static initialization

- All object alignments are one word.
- Struct members are laid out in declaration order with no padding between
  ordinary members. `sizeof(struct)` is the total word count.
- Union members start at offset zero; union size is the size of its largest
  member in words.
- Bit-fields are supported only for `int`, `signed int`, and `unsigned int`.
  Named widths are 1..16 bits, packed LSB-first in 16-bit allocation units,
  without straddling a word. A field that does not fit starts at the next
  word. An unnamed zero-width field starts the next word. A non-bit-field
  member starts at the next word. Plain `int` bit-fields are signed.
- Static initializers, including arrays/aggregates, string literals, zero
  initialization, data-pointer relocations, and function-pointer relocations,
  are materialized before `main`.

## 7. Calling convention

`SP` points to the next free word and the stack grows upward. All stack words
are 16-bit C bytes. Multiword objects are stored low word first.

### Call sequence

1. The caller evaluates argument expressions in any order permitted by C89,
   then lays out arguments in the ABI's fixed order.
2. Explicit arguments are pushed right-to-left. Each multiword argument is
   pushed low-word-first (word 0, then word 1) so the upward-growing stack
   preserves its low-word-first in-memory layout.
3. If the function returns an aggregate, `double`, or `long double`, the
   caller-allocated result pointer is pushed after all explicit arguments.
   This is the implicit first argument logically, but is physically adjacent
   to the return PC.
4. The caller pushes the raw ROM return PC and transfers control.
5. The callee raises `SP` by the size of its frame: locals, compiler
   temporaries and saved registers.
6. On return the callee lowers `SP` again, pops the return PC, and jumps to
   it. `SP` is then immediately after the argument block. The caller removes
   all explicit-argument words and the optional hidden-result-pointer word.

With `SP` as it is on entry to the callee:

| Relative to `SP` | Contents |
|---:|---|
| -1 | Raw ROM return PC |
| -2 | Hidden result pointer, if present |
| Below | Explicit arguments |

For parameter `i` of size `wi = sizeof(param_i)` words, let `Pi` be the sum of
the sizes of parameters 1 through i. Its low word is at:

```text
SP - 1 - Pi                  (no hidden result pointer)
SP - 2 - Pi                  (with hidden result pointer)
```

Later explicit parameters occupy successively lower addresses. The offset is
known from the function's declared parameter types, including when parameters
are multiword objects.

### Variadic functions

The physical layout is right-to-left, so unnamed arguments lie at lower
addresses than the named parameters. `va_start(ap, last_named)` initializes a
word cursor to the low-word address of the last named parameter in the original
call area. Each `va_arg(ap, T)` subtracts `sizeof(T)` words before reading the
value low-word-first. `va_end` ends use of the cursor. The hidden result pointer
is not part of the visible parameter sequence. `va_arg` must request the
promoted type actually passed; in particular, `float` varargs are `double`,
and 16-bit `unsigned char`/`unsigned short` varargs are `unsigned int`.

Argument expression evaluation order remains the order permitted by C89; the
physical push order does not impose a C evaluation-order guarantee.

### Aggregate arguments and results

Struct and union arguments are passed by value as contiguous object-representation
word copies. All struct/union results and results of four words (`double`,
`long double`, `long long`) use a
caller-allocated hidden destination pointer, physically pushed after explicit
arguments. There are no small-aggregate register-return exceptions.

## 8. Startup and termination

`hack-cc` generates the startup code (`startup_code()`), which

1. clears `[16, static_end)`;
2. sets `SP = max(256, static_end)`, `LCL = 0` and RAM[13] to 0;
3. stores the initial values of static objects, unpacking them if they are packed;
4. calls `main` through the normal ABI. If `main` has parameters (`argc`, `argv`),
   they are 0: words below the return address, never removed;
5. leaves `main`'s 16-bit return status in RAM[13] and enters the endless loop
   `($halt) @$halt 0;JMP`, which the emulators recognize.

It does not clear the screen. The state of `libhack` is ordinary static data.

RAM[0..15] scratch values other than the defined startup state are not C
program state and are not guaranteed initialized.

## 9. Linkage and symbols

- C external names are case-sensitive and emitted unchanged, except that names
  the assembler predefines (`SP`, `LCL`, `ARG`, `THIS`, `THAT`, `SCREEN`,
  `KBD`, `R0`-`R15`) get a `$` suffix. The reserved C name `__hack_sp` denotes
  the live stack pointer, RAM[0].
- The compiler emits a file's `static` objects and functions under their own names and
  those of a function as `name.N`. The linker gives all of them, and `.L` labels, a
  prefix `__hu<hash>_` that is unique to the file.
- Compiler/runtime labels and private helper symbols use the reserved
  `__hack_` or `.L` prefix. Compiler-generated block copies, aggregate initialization,
  and zero-fill MUST use inline code or private helpers, not calls to public
  library names such as `memcpy`.
- Duplicate strong definitions, unresolved external references, invalid
  relocations, static-RAM overflow, and ROM overflow are hard link/assembly
  errors.
- C89 standard-library identifiers remain reserved for external linkage even
  when the conforming freestanding headers do not declare or provide the
  corresponding hosted facilities. `libhack` exports selected standard-named
  functions with their specified C89 semantics; defining a user function with
  one of those names is outside the strictly conforming profile. Supporting
  such overrides, if desired, is a documented toolchain extension. The linker
  includes only the runtime functions that a program refers to.
- Function-pointer relocations apply the `+1` encoding after the ROM address is
  resolved.

## 10. What `-Os` does within a program

These changes are made by `hack-cc` when it links (`share_returns`, `share_calls`,
`share_sequences`). The objects that `-c` writes do not have them yet:

- A function of which every call is known (its address is not taken) may remove
  some of its argument words itself and return its result in `D`, too, by jumping to
  a shared `$returnN` or `$valueN`. Its callers then remove only the rest.
- Callers may push the last argument and the return address in a shared `$call0_f` or
  `$call1_f`.
- Instruction sequences may be moved into `$sharedN`, which take their return
  address in `D` and keep it in `__hack_v_shared`.

Assembly code that a C program calls must therefore return exactly as section 7 says;
names starting with `__hack_` are left alone.
