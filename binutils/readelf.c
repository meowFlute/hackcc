/* hack-readelf: show the structure of a Hack ELF file. */
#include "tool.h"
#include "hackvar.h"

#include <ctype.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static void usage(FILE *f)
{
    fprintf(f, "usage: %s [-ahlSsw] [-x SECTION] FILE.elf...\n"
               "  -a   all of -h -S -l -s\n"
               "  -h   the ELF header\n"
               "  -S   the section headers\n"
               "  -l   the program headers\n"
               "  -s   the symbol table\n"
               "  -x SECTION   the contents of a section in hex\n"
               "  -w   the debug information: files, functions, variables and types.\n"
               "       The readelf of the host prints the raw DWARF: readelf --debug-dump\n", tool);
}

static void header(const ElfFile *e)
{
    printf("ELF Header:\n"
           "  Class:                 ELF32\n"
           "  Data:                  2's complement, big endian\n"
           "  Type:                  %s\n"
           "  Machine:               nand2tetris Hack (0x%x, unregistered)\n"
           "  Entry point address:   0x%x\n"
           "  Number of segments:    %d\n"
           "  Number of sections:    %d\n",
           e->type == 2 ? "EXEC (Executable file)" : "other", e->machine, e->entry, e->nsegments, e->nsections);
}

static void place(uint32_t addr, char *buf, size_t len)
{
    bool ram;
    uint32_t w = hackelf_word(addr, &ram);
    snprintf(buf, len, "%s[%u]", ram ? "RAM" : "ROM", w);
}

static void sections(const ElfFile *e)
{
    static const char *const types[] = { "NULL", "PROGBITS", "SYMTAB", "STRTAB", "", "", "", "", "NOBITS" };
    printf("\nSection Headers:\n  [Nr] Name             Type      Addr     Word         Off    Size   Flg Lk Inf\n");
    for (int i = 0; i < e->nsections; i++) {
        const ElfSection *s = &e->sections[i];
        char word[20] = "", flags[4], *f = flags;
        if (s->flags & SHF_WRITE) *f++ = 'W';
        if (s->flags & SHF_ALLOC) { *f++ = 'A'; place(s->addr, word, sizeof word); }
        if (s->flags & SHF_EXEC) *f++ = 'X';
        *f = 0;
        printf("  [%2d] %-16s %-9s %08x %-12s %06x %06x %3s %2u %3u\n", i, s->name,
               s->type < 9 ? types[s->type] : "?", s->addr, word, s->offset, s->size, flags, s->link, s->info);
    }
}

static void segments(const ElfFile *e)
{
    printf("\nProgram Headers:\n  Type   Offset   VirtAddr   Word         FileSiz  MemSiz   Flg\n");
    for (int i = 0; i < e->nsegments; i++) {
        const ElfSegment *s = &e->segments[i];
        char word[20];
        place(s->vaddr, word, sizeof word);
        printf("  %-6s 0x%06x 0x%08x %-12s 0x%06x 0x%06x %c%c%c\n", s->type == 1 ? "LOAD" : "?", s->offset,
               s->vaddr, word, s->filesz, s->memsz, s->flags & 4 ? 'R' : ' ', s->flags & 2 ? 'W' : ' ',
               s->flags & 1 ? 'E' : ' ');
    }
}

static void symbols(const ElfFile *e)
{
    static const char *const types[] = { "NOTYPE", "OBJECT", "FUNC", "SECTION", "FILE" };
    printf("\nSymbol table contains %d entries:\n   Num:    Value  Word         Size Type    Bind   Ndx Name\n",
           e->nsymbols);
    for (int i = 0; i < e->nsymbols; i++) {
        const ElfSymbol *s = &e->symbols[i];
        char word[20], ndx[12];
        place(s->value, word, sizeof word);
        if (s->shndx == SHN_ABS) strcpy(ndx, "ABS");
        else if (!s->shndx) strcpy(ndx, "UND");
        else snprintf(ndx, sizeof ndx, "%u", s->shndx);
        printf("%6d: %08x %-12s %4u %-7s %-6s %3s %s\n", i, s->value, word, s->size,
               s->type < 5 ? types[s->type] : "?", s->bind == STB_LOCAL ? "LOCAL" : "GLOBAL", ndx, s->name);
    }
}

static void hex_dump(const ElfFile *e, const char *name)
{
    const ElfSection *s = hackelf_section(e, name);
    if (!s || !s->data) die("no data in section '%s'", name);
    printf("\nHex dump of section '%s':\n", name);
    for (uint32_t a = 0; a < s->size; a += 16) {
        printf("  %08x ", s->addr + a);
        for (uint32_t i = 0; i < 16; i++) {
            if (a + i < s->size) printf("%02x", s->data[a + i]);
            else printf("  ");
            if (i % 4 == 3) printf(" ");
        }
        for (uint32_t i = a; i < a + 16 && i < s->size; i++) printf("%c", isprint(s->data[i]) ? s->data[i] : '.');
        printf("\n");
    }
}

/* "[3]*{x}" as "struct pt *[3]", more or less */
static void type_name(const HackMap *m, const char *t, char *buf, size_t len)
{
    static const struct { char c; const char *name; } basic[] = {
        {'c', "char"}, {'C', "unsigned char"}, {'h', "short"}, {'H', "unsigned short"}, {'i', "int"},
        {'I', "unsigned"}, {'l', "long"}, {'L', "unsigned long"}, {'q', "long long"},
        {'Q', "unsigned long long"}, {'f', "float"}, {'d', "double"},
        {'v', "void"}, {'F', "function"},
    };
    char suffix[100] = "";
    for (; *t == '*' || *t == '['; t++) {
        char part[40] = "*";
        if (*t == '[') { sprintf(part, "[%ld]", strtol(t + 1, NULL, 10)); t = strchr(t, ']'); }
        if (strlen(suffix) + strlen(part) + 1 < sizeof suffix) {
            if (*part == '*') { memmove(suffix + 1, suffix, strlen(suffix) + 1); *suffix = '*'; }
            else strcat(suffix, part);
        }
    }
    const char *name = "?";
    for (size_t i = 0; i < sizeof basic / sizeof basic[0]; i++) if (basic[i].c == *t) name = basic[i].name;
    if (*t == '{')
        for (int i = 0; i < m->nstructs; i++)
            if (strlen(m->structs[i].id) == strcspn(t + 1, "}") &&
                !strncmp(m->structs[i].id, t + 1, strlen(m->structs[i].id))) {
                snprintf(buf, len, "%s %s%s%s", m->structs[i].is_union ? "union" : "struct",
                         strcmp(m->structs[i].tag, "-") ? m->structs[i].tag : "<anonymous>",
                         *suffix ? " " : "", suffix);
                return;
            }
    snprintf(buf, len, "%s%s%s", name, *suffix ? " " : "", suffix);
}

static void state_text(const char *s, char *buf, size_t len)
{
    int n = atoi(s + 1);
    switch (*s) {
    case 's': snprintf(buf, len, "stack %+d", n); break;
    case 'r': snprintf(buf, len, "R%s", s + 1); break;
    case 'c': snprintf(buf, len, "constant %s", s + 1); break;
    case 'u': snprintf(buf, len, "not set yet"); break;
    case 'o': snprintf(buf, len, "optimized out"); break;
    case 'g': snprintf(buf, len, "static"); break;
    default: snprintf(buf, len, "-"); break;
    }
}

static void debug_info(const char *path)
{
    char err[600], type[300], text[100];
    HackMap *m = hackmap_load(path, err, sizeof err);
    if (!m) die("%s", err);
    for (int u = 0; u < m->nunits; u++) {
        uint32_t end = u + 1 < m->nunits ? m->units[u + 1].addr : HACK_ROM_WORDS;
        printf("\nCompile unit %s\n", m->units[u].path);
        for (int i = 0; i < m->nstructs; i++) {
            const HackStruct *s = &m->structs[i];
            if (s->unit != u) continue;
            printf("  %s %s, %d words\n", s->is_union ? "union" : "struct",
                   strcmp(s->tag, "-") ? s->tag : "<anonymous>", s->size);
            for (int k = 0; k < s->nmembers; k++) {
                type_name(m, s->members[k].type, type, sizeof type);
                printf("    +%d  %s: %s", s->members[k].offset, s->members[k].name, type);
                if (s->members[k].bits) printf(", bits %d-%d", s->members[k].bitoff,
                                               s->members[k].bitoff + s->members[k].bits - 1);
                printf("\n");
            }
        }
        for (int i = 0; i < m->nglobals; i++) {
            uint16_t a;
            bool label;
            if (m->globals[i].unit != u || !hackmap_lookup(m, m->globals[i].name, &a, &label)) continue;
            type_name(m, m->globals[i].type, type, sizeof type);
            printf("  RAM[%u] %s: %s\n", a, hackmap_c_name(m->globals[i].name), type);
        }
        for (int f = 0; f < m->nfuncs; f++) {
            uint16_t a = m->funcs[f].addr;
            uint32_t line;
            const char *file, *ret = NULL;
            if (a < m->units[u].addr || a >= end || !hackmap_line(m, a, &file, &line)) continue;
            for (int i = 0; i < m->nftypes; i++)
                if (!strcmp(m->ftypes[i].name, m->funcs[f].name)) ret = m->ftypes[i].type;
            type_name(m, ret ? ret : "v", type, sizeof type);
            printf("  ROM[%u] %s() returning %s, %s:%u\n", a, hackmap_c_name(m->funcs[f].name), type, file, line);
            for (int i = 0; i < m->nlocals; i++) {
                if (m->locals[i].func != a) continue;
                type_name(m, m->locals[i].type, type, sizeof type);
                printf("    %s: %s\n", m->locals[i].name, type);
                uint32_t stop = f + 1 < m->nfuncs ? m->funcs[f + 1].addr : HACK_ROM_WORDS;
                for (int k = 0; k < m->nevents; k++) {
                    const HackEvent *v = &m->events[k];
                    if (v->var != m->locals[i].index || v->addr < a || v->addr >= stop) continue;
                    state_text(v->state, text, sizeof text);
                    printf("      from %u: %s\n", v->addr, text);
                }
            }
        }
    }
    hackmap_free(m);
}

int main(int argc, char **argv)
{
    const char *slash = strrchr(argv[0], '/'), *hex = NULL;
    static const struct option options[] = {
        {"all", 0, 0, 'a'}, {"file-header", 0, 0, 'h'}, {"sections", 0, 0, 'S'}, {"segments", 0, 0, 'l'},
        {"symbols", 0, 0, 's'}, {"syms", 0, 0, 's'}, {"hex-dump", 1, 0, 'x'}, {"debug-dump", 0, 0, 'w'},
        {"help", 0, 0, 'H'}, {0, 0, 0, 0}
    };
    tool = slash ? slash + 1 : argv[0];
    bool h = false, S = false, l = false, s = false, w = false;
    int c;
    while ((c = getopt_long(argc, argv, "ahlSsx:w", options, NULL)) != -1)
        switch (c) {
        case 'a': h = S = l = s = true; break;
        case 'h': h = true; break;
        case 'S': S = true; break;
        case 'l': l = true; break;
        case 's': s = true; break;
        case 'x': hex = optarg; break;
        case 'w': w = true; break;
        case 'H': usage(stdout); return 0;
        default: usage(stderr); return 1;
        }
    if (optind == argc || !(h || S || l || s || hex || w)) { usage(stderr); return 1; }
    for (int i = optind; i < argc; i++) {
        ElfFile *e = open_elf(argv[i]);
        if (argc - optind > 1) printf("\nFile: %s\n", argv[i]);
        if (h) header(e);
        if (S) sections(e);
        if (l) segments(e);
        if (s) symbols(e);
        if (hex) hex_dump(e, hex);
        if (w) debug_info(argv[i]);
        hackelf_close(e);
    }
    return 0;
}
