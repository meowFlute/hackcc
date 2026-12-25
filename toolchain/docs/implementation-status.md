# Hack C89 implementation status

**As of:** 2026-12-25

See [the ABI](hack-c89-abi.md) and [conformance profile](c89-conformance.md) for the
requirements. This page records what has been demonstrated.

## Components

| Part | Where |
|---|---|
| Preprocessor, C front end (from PCC) | `compiler/pcc/` |
| Back end | `compiler/hack/` |
| Driver and linker | `scripts/hack-cc` |
| Assembler | `scripts/hackasm.py` |
| Arithmetic and call helpers | `toolchain/runtime/hack_rt.s` |
| Software floating point | `toolchain/runtime/f_*.c`, `hack_float.h` |
| `libhack`, C89 headers | `toolchain/runtime/*.c`, `toolchain/include/` |

`compiler/pcc/` was imported unmodified in the first commit; `git log -p compiler/pcc`
shows what was changed since. PCC's second pass, made for machines with many registers
and address modes, is not used.

## What works

- The C89 language: `test_compiler.py` and `test_c89.py` pass at every level.
- `float` (binary32) and `double`/`long double` (binary64), bit for bit as IEEE hardware.
- C99 for a freestanding implementation, with `--std=c99`: `test_c99.py` has a program for
  each feature. `long long` has 64 bits. An `inline` function is called like any other,
  except with `always_inline`.
- `<float.h>`, `<limits.h>`, `<stdarg.h>`, `<stddef.h>`, for C99 also `<iso646.h>`,
  `<stdbool.h>` and `<stdint.h>`, and `libhack`. There is no `int8_t`: a byte has 16 bits.
- `--std=c89` is the strict mode. Without it, GNU extensions such as `//` comments and
  mixed declarations are accepted. `-w` hides warnings.
- HackOS runs. At `-Os` it is about 26,000 words.
- Debug information: lines, functions, types, and where each variable is at every
  instruction, also in optimized code. `hackdbg` and `hack-readelf` show it.

## Known gaps

None of these is a deviation from freestanding C89 that is known.

- The compiler has not been run on an independent conformance suite.
- There is no check for stack overflow: the stack can run into the heap, or the screen.
- `hack_putc` at `-Os` takes more cycles than at `-O1`; `-Os` is for size alone.
- C99: `_Complex` is missing, which only a hosted implementation needs. A `const` or
  `volatile` between the brackets of an array parameter is accepted and ignored.
- `long long` is slow: an addition takes about 300 instructions, a multiplication or
  division thousands. Arrays of variable size take `malloc` into the program.
- GNU extensions are only as good as PCC's front end; they are not tested. There is no
  `alloca`.

Decisions, not gaps:

- `hack-cc -c` writes assembly text, not ELF. Such objects can be linked with others and
  with C files. The linker works on this text, and `-Os` depends on seeing it all. The
  binutils therefore read only finished programs.
- `main(int argc, char **argv)` gets zeros: nothing starts programs with arguments.

## The back end

PCC's first pass gives expression trees. `compiler/hack/` makes Hack code of them in
these steps:

1. `target.c`: the target's types, conversions, data and calling convention.
2. `gen.c`: trees become a list of Hack instructions. Variables and temporaries live in
   *cells*, of which there is no limit.
3. `opt.c`: improves the list: jumps, repeated loads, dead stores, instructions that can
   be joined, such as `D=M`, `@x`, `M=D+1`.
4. `alloc.c`: gives cells the words RAM[2..15], by how often they are used, and the rest
   places on the stack; `opt.c` then runs again.
5. `where.c`: finds where each variable is, for the debugger. `debug.c` collects the
   variables and types, and describes the directives that carry them.
6. `emit.c`: writes the instructions, addressing the stack relative to `SP`. There is no
   frame pointer, as the depth of the stack is known everywhere. `check_depth()`
   stops the compiler if a jump and its label disagree about it.

`hostfloat.c` folds floating constants with the host's arithmetic.

`-Os`: the driver also moves repeated instruction sequences into shared routines, lets a
function pop its own arguments if all its calls are known, and compresses initial data.

## Tests

- `make test` runs them, a few at a time.
- `test_c89.py`: programs that require a diagnostic, valid constructs, the minimum
  translation limits, semantics, and floating point compared with the host's.
- `test_folding.py`: floating constant expressions, compared with the host's.
- `fuzz/fuzz.py`: random programs, compared with a host model of the target's types;
  with `-w` also `long long`.
- `test_random_programs.py`: random programs that once found a bug.
- `fuzz/shrink.py`: finds and shortens what is wrong in a program that `fuzz.py` kept.
- `fuzz/locals.py`: variables seen by a debugger in optimized code against `-O0`. Run
  it and `fuzz.py` for some minutes, with a new `-s`, after changing the back end.

This is testing, not certification.
