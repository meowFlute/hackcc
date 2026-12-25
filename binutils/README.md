# hack-binutils

GNU-like tools for Hack programs, in C. They read ELF, Intel HEX, `.hack`, `.bin`
and `.mem` files.

| Tool | Purpose |
|---|---|
| `hack-objdump` | `-d` disassembly, `-S` with source, `-h`, `-t`, `-s` |
| `hack-readelf` | headers, sections, symbols; `-w` debug information |
| `hack-nm`, `hack-size` | symbols; words of ROM and RAM used |
| `hack-addr2line` | ROM address to function and line |
| `hack-objcopy` | conversion between the formats, chosen by the file name |
| `hack-strip` | removes symbols and debug information |

    ../scripts/hack-cc prog.c -o prog.elf
    ./hack-objdump -S prog.elf
    ./hack-objcopy prog.elf prog.hex        # for the emulators
    ./hack-objcopy prog.elf prog.mem        # for Verilog: vvp ... +hex=prog.mem

The files are ELF32, big-endian, machine 0x4841 ("HA"), DWARF 4. Addresses count
bytes: ROM word *n* is at 2*n*, RAM word *n* at 0x800000 + 2*n*. The host's `readelf`
and `gdb` can read them too. In an Intel HEX file, too, addresses are twice the word's.

There are no relocatable object files and no linker: `hack-cc` puts a program
together as assembly text, so every ELF file is a finished program.

`make`, `make test`.
