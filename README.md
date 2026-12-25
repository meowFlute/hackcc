# hackcc

A C89 and C99 compiler, assembler and binary utilities for the Hack computer of
[nand2tetris](https://www.nand2tetris.org/): 16-bit words, 32K of ROM, two registers.

| | |
|---|---|
| `scripts/hack-cc` | compiler driver and linker: C to `.hack`, `.asm`, `.elf`, `.hex`, `.bin` and `.mem` |
| `scripts/hackasm.py` | assembler and disassembler |
| `compiler/` | the compiler: [PCC](https://github.com/PortableCC/pcc)'s preprocessor and front end, and a back end for Hack |
| `binutils/` | `hack-objdump`, `-readelf`, `-nm`, `-size`, `-addr2line`, `-objcopy`, `-strip` |
| `toolchain/` | headers, runtime library, tests, [documentation](toolchain/docs/README.md) |

    sudo apt install gcc make bison flex python3
    make
    scripts/hack-cc prog.c                      # -O0, or -Os for small code
    binutils/hack-objdump -S prog.elf

`hack-cc` writes the program in every format, into the current directory: `prog.hack`
(with `prog.hack.map` for debuggers), `.asm`, `.elf`, `.hex`, `.bin` and `.mem`. `-o NAME`
gives them another name, and `-o prog.elf` writes only that one. To replace a `.asm`
file that it did not make itself, it must be told `-o prog.asm`.

`prog.asm` and `prog.hack` run in the [nand2tetris web IDE](https://nand2tetris.github.io/web-ide/):
load either in its CPU emulator, or `prog.asm` in its assembler. `main`'s result is in RAM[13].

See the
[status](toolchain/docs/implementation-status.md) for what works, and [AGENTS.md](AGENTS.md)
to work on it.

## Packages

[Releases](https://github.com/meowFlute/hackcc/releases) have it built, with nothing else
to install:

- **Linux** (Debian, Ubuntu; amd64, arm64): `sudo apt install ./hackcc_*.deb`
- **macOS** (Apple silicon): unpack the `.tar.gz` and add its `bin` to `PATH`. The programs
  are not signed: first run `xattr -dr com.apple.quarantine` on the directory.
- **Windows** (x64): unpack the `.zip` and add its `bin` to `PATH`. They are not signed
  here either, so Windows may ask before it runs them.

The assembler is `hackasm` there.

## Running programs

To run programs, use [hackemu](https://github.com/meowFlute/hackemu), which has a
debugger and a window with the Hack's screen. `make test` needs it, too: in `../hackemu`,
or where `HACK_EMULATOR` says (the directory with `hack.c`).

## Licence

BSD 2-clause, see [LICENSE](LICENSE), except for `compiler/pcc/`, which has the licences
listed in [compiler/pcc/LICENSE.md](compiler/pcc/LICENSE.md). This product includes
software developed or owned by Caldera International, Inc.
