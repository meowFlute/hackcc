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
- `<float.h>`, `<limits.h>`, `<stdarg.h>`, `<stddef.h>`, and `libhack`.
- `--std=c89` is the strict mode. Without it, GNU extensions such as `//` comments and
  mixed declarations are accepted. `-w` hides warnings.
- HackOS runs. At `-Os` it is about 26,000 words.
- Debug information: lines, functions, types, and where each variable is at every
  instruction, also in optimized code. `hackdbg` and `hack-readelf` show it.

## Known gaps

- An array or address of a member of a `const` struct is not itself taken as `const`, so
  that assigning it to a plain pointer is not reported.
- An identifier declared implicitly by a call stays visible after the block ends.
- `hack-cc` accepts only `int main(void)`; the environment is freestanding.
- `malloc` neither splits nor coalesces blocks.
- There is no relocatable object format; `-c` output is assembly text.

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
   frame pointer, as the depth of the stack is known everywhere.

`hostfloat.c` folds floating constants with the host's arithmetic.

`-Os`: the driver also moves repeated instruction sequences into shared routines, lets a
function pop its own arguments if all its calls are known, and compresses initial data.

## Tests

- `make test` runs them, a few at a time.
- `test_c89.py`: 166 programs that require a diagnostic, valid constructs, the minimum
  translation limits, semantics, and floating point compared with the host's.
- `test_folding.py`: floating constant expressions, compared with the host's.
- `fuzz/fuzz.py`: random programs, compared with a host model of the target's types.
- `fuzz/locals.py`: variables seen by a debugger at `-O1` against those at `-O0`.

This is testing, not certification.
