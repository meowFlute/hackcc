# hackcc — notes for agents

A C89 and C99 compiler, assembler, linker and binutils for the Hack computer of nand2tetris
(16-bit words, word-addressed RAM, 32K words of ROM, registers A and D). The owner
prefers **C**; the driver and assembler are Python.

## Where things are

| | |
|---|---|
| `compiler/pcc/` | PCC's preprocessor and first pass (front end). Imported unmodified in the first commit; `git log -p compiler/pcc` shows our changes |
| `compiler/hack/` | our back end, and the debug information |
| `scripts/hack-cc` | driver **and linker**: `hack-cpp`, `hack-ccom`, linking of assembly text, startup code, `-Os` sharing |
| `scripts/hackasm.py` | assembler, disassembler; writes the `.map` with debug information |
| `binutils/` | `hack-objcopy` (makes the ELF, hex, ... files), `-objdump`, `-readelf`, `-nm`, ... |
| `toolchain/runtime/` | arithmetic helpers (`hack_rt.s`), software floating point (`f_*.c`), libhack |
| `toolchain/docs/` | [ABI](toolchain/docs/hack-c89-abi.md), [libhack](toolchain/docs/libhack-api.md), [C89 profile](toolchain/docs/c89-conformance.md), [**status, known gaps, how the back end works**](toolchain/docs/implementation-status.md) |
| `packaging/` | `build.sh` makes the package for the system it runs on, `check.sh` tries one. `windows.h` has what Windows lacks of POSIX; keep that out of the sources |
| `.github/workflows/` | `release.yml`: see below. `packages.yml`: tests and packages after every push; the packages must compile the same programs to the same words on every system |
| `docs/hack_language_spec.md` | the instruction set |

Related repositories: `hackemu` (emulators, debugger), `hackos`, `hack-games`, and
`nand2tetris_verilog`, which includes all four as submodules, side by side. Tests need
hackemu in `../hackemu`, or the directory with `hack.c` in `HACK_EMULATOR`.

## Commands

```sh
make                                    # gcc, make, bison, flex, python3
make test                               # everything, about a minute; tests in parallel
scripts/run-tests [-j N] PATTERN        # tests whose name contains PATTERN
scripts/hack-cc prog.c                  # all formats: prog.hack .hack.map .asm .elf .hex .bin .mem
scripts/hack-cc -O1 prog.c -o prog.elf  # only that one; -S FILE: linked assembly with directives
scripts/hack-cc -c a.c b.c              # a.o b.o (assembly text), to link later
../hackemu/emulator/hackemu -d R13 prog.elf     # main's result; -d SYMBOL, -t trace
compiler/hack-ccom -std=gnu89 -g -mO1 -xtemps - < preprocessed.c     # one file's assembly
```

## Releases

1. Write the new number in `VERSION` and push. `packages.yml` tests and packages it.
2. On GitHub: Actions, *release*, *Run workflow*. It makes a draft release of the packages
   of that run, without building again. It refuses a commit that has not passed.
3. Edit the draft and publish it. Only then does GitHub make the tag, `v` and the number.

`packaging/build.sh` makes the package here, in `dist/`.

## The compiler

`hack-cpp file.c | hack-ccom` → assembly text with directives → `hack-cc` links →
`hackasm.py` → `.hack` and `.map` → `hack-objcopy`.

Order of work on a function in `compiler/hack/`: `gen.c` (trees to instructions on
unlimited *cells*) → `opt.c` → `alloc.c` (cells to RAM[2..15] or the stack) → `opt.c`
again → `where.c` (debug information) → `emit.c`. `hack.h` has the data structures;
its comments and those at the top of each file are the reference.

Directives: `.func .var .init .reloc .unit` are read by `hack-cc`; `.loc .sp .save .lvar
.lv .gvar .ftype .struct .member` are debug information, described in
`compiler/hack/debug.c` and `binutils/lib/hackmap.h`.

Things that have caused bugs:

- Runtime helpers overwrite RAM[2,3,4,9,13], and floating point the accumulators
  `__hack_v_fa` and `__hack_v_fb`. Before keeping an operand there, ask whether
  computing the other one, *or its address*, needs them (`helped()`, `has_float()`).
- `operand()` returns 0 for a constant (use A) and `C_MEM` for a variable (use M). Add
  its result; do not assume memory.
- Debug notes (`I_LOC`, `I_VAL`) are in the instruction list. Every pass over it must
  skip them (`IS_NOTE`) and keep them true.
- After every instruction that changes `SP` there is a `.sp`. Code in `hack-cc` that moves
  or removes instructions must keep that right, or the debugger shows wrong frames.
- In PCC's first pass, `n_sp`, `n_rval` and `n_right` share storage. Qualifiers of a pointed-to
  basic type are in the low bits of `n_qual` (`CON >> TSHIFT`), see `addqual()`.
- `.asm` output (`portable()` in `hackasm.py`) is for the nand2tetris web IDE, which accepts
  only the book's syntax: `D+A` but not `A+D`, `MD` and `AMD` in this order, no `@x+1`.
- `emit.c` counts the depth of the stack from top to bottom of a function. A pass that moves or
  removes code must leave pushes and pops balanced before a jump and in what it removes.
  "the stack is N or M deep at a label" means that one did not.
- An `inline` function is kept as trees and compiled later. What the back end remembers of the
  function being parsed goes through `exchange_function()`.
- PCC's constant folding is replaced by `hostfloat.c`; PCC's own rounds wrongly for us.
- Constants are 64 bits wide during folding: mask and sign-extend to the target's type.

## After a change

1. `make test`.
2. Back end changed: `toolchain/tests/fuzz/fuzz.py -t 300 -j 4 -s NEW_SEED --keep DIR`, the same
   with `-w` for programs with `long long`, and
   `fuzz/locals.py` for debug information. Do not rebuild meanwhile: they use the
   compiler in place.
3. For a failure: `fuzz/shrink.py DIR/sSEED`. Fix it, add a small test to
   `test_compiler.py`, and the seed to `test_random_programs.py`.
4. Code size or speed: compare HackOS (`hack-size hackos.elf` in hackos) and Invaders.
5. Keep `toolchain/docs/` true, above all the list of known gaps.

Tests of behaviour run at `-O0 -O1 -O2 -Os` (`check_all_levels`). Expected values of
floating point come from the host.

## Rules

- **Shared files:** `hackelf`, `hackmap` and `hackvar` (`.c`, `.h`) in `binutils/lib/` are identical to
  those in `hackemu/emulator/`. Change both; `make test-shared` in nand2tetris_verilog
  compares them. `hack.c` and `hack.h` differ on purpose: here they do not run programs.
- **Licences:** keep all notices in `compiler/pcc/`. An earlier compiler of this project was
  based on vbcc, which may not be published when modified. Do not copy anything from
  vbcc, vasm or vlink, and do not add their code, patches or binaries.
- Single branch, `main`. Commits by topic; the message says what changed for the user.
- After pushing here, nand2tetris_verilog needs a commit with the new revision
  (`make update` there).
