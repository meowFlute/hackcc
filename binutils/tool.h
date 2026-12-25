/* tool.h -- what the hack-* binary utilities have in common. */
#ifndef TOOL_H
#define TOOL_H

#include "hack.h"
#include "hackelf.h"

#include <stdio.h>

typedef enum { FMT_AUTO, FMT_ELF, FMT_HACK, FMT_BINARY, FMT_IHEX, FMT_VERILOG } Format;

typedef struct {
    const char *path;
    Hack       *cpu;                    /* only its ROM is used */
    ElfFile    *elf;                    /* NULL for other formats */
    HackMap    *map;                    /* NULL if there is no debug information */
} Program;

extern const char *tool;                /* name for messages */

/* the name of the program in argv[0], without its directory */
const char *tool_name(const char *path);
void     die(const char *fmt, ...);
/* bfd names: elf32-hack, hack, binary, ihex, verilog */
Format   format_by_name(const char *name);
/* Debug information comes from the ELF file, or from PATH.map if that exists. */
Program  load_program(const char *path, Format format);
ElfFile *open_elf(const char *path);
/* function at a ROM word address and the offset in it, or NULL */
const ElfSymbol *symbol_at(const ElfFile *e, uint32_t word, uint32_t *offset);

#endif
