#include "tool.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

const char *tool = "hack-tool";

const char *tool_name(const char *path)
{
    const char *name = path;
    for (; *path; path++) if (*path == '/' || *path == '\\') name = path + 1;
    return name;
}

void die(const char *fmt, ...)
{
    va_list ap;
    fflush(stdout);
    fprintf(stderr, "%s: ", tool);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(1);
}

Format format_by_name(const char *name)
{
    static const struct { const char *name; Format f; } names[] = {
        {"elf32-hack", FMT_ELF}, {"elf", FMT_ELF}, {"hack", FMT_HACK}, {"binary", FMT_BINARY},
        {"ihex", FMT_IHEX}, {"verilog", FMT_VERILOG},
    };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (!strcmp(names[i].name, name)) return names[i].f;
    die("unknown format '%s' (elf32-hack, hack, binary, ihex, verilog)", name);
    return FMT_AUTO;
}

/* The objects of hack-cc -c are assembly text, which starts with a directive. */
static void refuse_object(const char *path)
{
    FILE *f = fopen(path, "r");
    int c = f ? fgetc(f) : EOF;
    if (f) fclose(f);
    if (c == '.') die("%s: an object of hack-cc -c is assembly text; link it first", path);
}

ElfFile *open_elf(const char *path)
{
    refuse_object(path);
    char err[600];
    ElfFile *e = hackelf_open(path, err, sizeof err);
    if (!e) die("%s", err);
    return e;
}

Program load_program(const char *path, Format format)
{
    Program p = { .path = path, .cpu = hack_new(NULL) };
    char err[600], map[4096];
    if (!p.cpu) die("out of memory");
    int n = format == FMT_BINARY ? hack_load_binary_file(p.cpu, path, err, sizeof err)
                                 : hack_load_file(p.cpu, path, err, sizeof err);
    if (n < 0) {
        refuse_object(path);
        die("%s", err);
    }
    if (hackelf_is(path)) {
        p.elf = open_elf(path);
        snprintf(map, sizeof map, "%s", path);
    } else {
        snprintf(map, sizeof map, "%s.map", path);
    }
    FILE *f = fopen(map, "rb");
    if (f) {
        fclose(f);
        p.map = hackmap_load(map, err, sizeof err);
        if (!p.map) die("%s", err);
    }
    return p;
}

const ElfSymbol *symbol_at(const ElfFile *e, uint32_t word, uint32_t *offset)
{
    const ElfSymbol *best = NULL;
    for (int i = 0; e && i < e->nsymbols; i++) {
        const ElfSymbol *s = &e->symbols[i];
        bool ram;
        uint32_t w = hackelf_word(s->value, &ram);
        if (ram || (s->type != STT_FUNC && s->type != STT_NOTYPE) || !*s->name || w > word) continue;
        if (!best || s->value > best->value || (s->value == best->value && s->type == STT_FUNC)) best = s;
    }
    if (best) *offset = word - best->value / 2;
    return best;
}
