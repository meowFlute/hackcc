# hackcc

A C89 compiler, assembler and binary utilities for the Hack computer of
[nand2tetris](https://www.nand2tetris.org/): 16-bit words, 32K of ROM, two registers.

| | |
|---|---|
| `scripts/hack-cc` | compiler driver and linker: C to `.elf`, `.hex`, `.bin`, `.mem` or `.hack` |
| `scripts/hackasm.py` | assembler and disassembler |
| `compiler/` | the compiler: [PCC](https://github.com/PortableCC/pcc)'s preprocessor and front end, and a back end for Hack |
| `binutils/` | `hack-objdump`, `-readelf`, `-nm`, `-size`, `-addr2line`, `-objcopy`, `-strip` |
| `toolchain/` | headers, runtime library, tests, [documentation](toolchain/docs/README.md) |

    sudo apt install gcc make bison flex python3
    make
    scripts/hack-cc -O1 prog.c -o prog.elf      # -O0, or -Os for small code
    binutils/hack-objdump -S prog.elf

See the
[status](toolchain/docs/implementation-status.md) for what works, and [AGENTS.md](AGENTS.md)
to work on it.

To run programs, use [hackemu](https://github.com/meowFlute/hackemu), which has a
debugger and a window with the Hack's screen. `make test` needs it, too: in `../hackemu`,
or where `HACK_EMULATOR` says (the directory with `hack.c`).

## Licence

BSD 2-clause, see [LICENSE](LICENSE), except for `compiler/pcc/`, which has the licences
listed in [compiler/pcc/LICENSE.md](compiler/pcc/LICENSE.md). This product includes
software developed or owned by Caldera International, Inc.
