/* hack-objdump: disassemble programs. */
#include "tool.h"

#include <ctype.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static void usage(FILE *f)
{
    fprintf(f, "usage: %s [-dSlfhts] [-F FORMAT] [-j NAME] FILE...\n"
               "  -d   disassemble\n"
               "  -S   disassemble, with the source lines\n"
               "  -l   disassemble, with file names and line numbers\n"
               "  -j NAME   disassemble only this function\n"
               "  -f   print the file header\n"
               "  -h   print the sections\n"
               "  -t   print the symbols\n"
               "  -s   print the contents of ROM in hex\n"
               "  -F FORMAT   needed only for files of the format 'binary'\n"
               "FILE may be in any format hack-objcopy knows. ROM and RAM addresses count words.\n", tool);
}

typedef struct { const char *name; char **lines; int n; } Source;

/* The lines of a file; none if it cannot be read. */
static const Source *source(const char *path)
{
    static Source *all;
    static int n;
    for (int i = 0; i < n; i++) if (!strcmp(all[i].name, path)) return &all[i];
    Source *s = hackmap_push(&all, &n, sizeof *s);
    if (!s) die("out of memory");
    s->name = path;
    char line[2000];
    FILE *f = fopen(path, "r");
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char **l = hackmap_push(&s->lines, &s->n, sizeof *l);
        if (l) *l = strdup(line);
    }
    if (f) fclose(f);
    return s;
}

/* What an @N may refer to: it depends on what the next instruction does with A. */
static void operand(const Program *p, uint32_t at, char *buf, size_t len)
{
    uint16_t value = p->cpu->rom[at];
    uint16_t next = at + 1 < p->cpu->rom_len ? p->cpu->rom[at + 1] : 0;
    *buf = 0;
    bool c = (next & 0xE000) == 0xE000;
    bool jump = c && (next & 7), memory = c && ((next & 0x1000) || (next & 8));
    if (jump) {
        uint32_t offset;
        const ElfSymbol *s = symbol_at(p->elf, value, &offset);
        if (s && offset) snprintf(buf, len, "<%s+%u>", s->name, offset);
        else if (s) snprintf(buf, len, "<%s>", s->name);
        else if (p->map && hackmap_label_at(p->map, value))
            snprintf(buf, len, "<%s>", hackmap_c_name(hackmap_label_at(p->map, value)));
        return;
    }
    static const char *const names[] = { "SP", "LCL", "ARG", "THIS", "THAT" };
    if (memory && value < 5) { snprintf(buf, len, "%s", names[value]); return; }
    if (memory && value < 16) { snprintf(buf, len, "R%u", value); return; }
    if (memory && value == HACK_KBD) { snprintf(buf, len, "KBD"); return; }
    if (value < 16) return;
    for (int i = 0; p->elf && i < p->elf->nsymbols; i++) {
        const ElfSymbol *s = &p->elf->symbols[i];
        bool ram;
        uint32_t w = hackelf_word(s->value, &ram);
        if (s->type != STT_OBJECT || !ram || value < w || value >= w + s->size / 2) continue;
        if (!memory && value != w) continue;            /* could be just a number */
        if (value == w) snprintf(buf, len, "%s", s->name);
        else snprintf(buf, len, "%s+%u", s->name, value - w);
        return;
    }
    if (!p->elf && memory && p->map && hackmap_var_at(p->map, value))
        snprintf(buf, len, "%s", hackmap_c_name(hackmap_var_at(p->map, value)));
}

static const char *function_at(const Program *p, uint32_t a)
{
    for (int i = 0; p->elf && i < p->elf->nsymbols; i++) {
        const ElfSymbol *s = &p->elf->symbols[i];
        if (s->value == 2 * a && *s->name && (s->type == STT_FUNC || s->type == STT_NOTYPE)) return s->name;
    }
    for (int i = 0; !p->elf && p->map && i < p->map->nfuncs; i++)
        if (p->map->funcs[i].addr == a) return hackmap_c_name(p->map->funcs[i].name);
    return !p->elf && p->map && !p->map->nfuncs ? hackmap_label_at(p->map, (uint16_t)a) : NULL;
}

static void disassemble(const Program *p, const char *only, bool lines, bool text)
{
    const char *last_file = NULL;
    uint32_t last_line = 0;
    bool on = !only, found = on;
    if (!only && !function_at(p, 0)) printf("\n0000 <.text>:\n");
    for (uint32_t a = 0; a < p->cpu->rom_len; a++) {
        const char *name = function_at(p, a), *file;
        uint32_t line;
        if (name) {
            if (only) on = !strcmp(only, name);
            found |= on;
            if (on) printf("\n%04x <%s>:\n", a, name);
        }
        if (!on) continue;
        if ((lines || text) && p->map && hackmap_line(p->map, (uint16_t)a, &file, &line) &&
            (file != last_file || line != last_line)) {
            const Source *s = text ? source(file) : NULL;
            if (lines || (text && line > (uint32_t)s->n)) printf("%s:%u\n", file, line);
            if (text) {
                /* lines without code of their own that lead here */
                uint32_t from = file == last_file && line > last_line && line - last_line < 12 ? last_line + 1 : line;
                for (uint32_t l = from; l <= line && l <= (uint32_t)s->n; l++) printf("%s\n", s->lines[l - 1]);
            }
            last_file = file;
            last_line = line;
        }
        uint16_t w = p->cpu->rom[a];
        char buf[40], ref[300] = "";
        const char *mnemonic = hack_disasm(w, buf, sizeof buf);
        if (!(w & 0x8000)) operand(p, a, ref, sizeof ref);
        if (*ref) printf("%5x:\t%04x\t%-12s// %s\n", a, w, mnemonic, ref);
        else printf("%5x:\t%04x\t%s\n", a, w, mnemonic ? mnemonic : ".word");
    }
    if (!found) die("%s: no function '%s'", p->path, only);
}

static void headers(const Program *p)
{
    if (p->elf) {
        printf("\nSections:\nIdx Name            Words   Address   File off\n");
        for (int i = 1; i < p->elf->nsections; i++) {
            const ElfSection *s = &p->elf->sections[i];
            bool ram;
            uint32_t w = hackelf_word(s->addr, &ram);
            if (!(s->flags & SHF_ALLOC)) continue;
            printf("%3d %-15s %5u   %s %04x  %08x\n", i, s->name, s->size / 2, ram ? "RAM" : "ROM", w, s->offset);
        }
    } else {
        printf("\nSections:\nIdx Name            Words   Address\n  1 .text           %5u   ROM 0000\n",
               p->cpu->rom_len);
    }
}

static void symbol_table(const Program *p)
{
    printf("\nSYMBOL TABLE:\n");
    for (int i = 1; p->elf && i < p->elf->nsymbols; i++) {
        const ElfSymbol *s = &p->elf->symbols[i];
        bool ram;
        uint32_t w = hackelf_word(s->value, &ram);
        if (s->type == STT_SECTION) continue;
        printf("%s %04x %c %c %5u %s\n", ram ? "RAM" : "ROM", w, s->bind == STB_LOCAL ? 'l' : 'g',
               s->type == STT_FUNC ? 'F' : s->type == STT_OBJECT ? 'O' : ' ', s->size / 2, s->name);
    }
}

static void contents(const Program *p)
{
    printf("\nContents of ROM:\n");
    for (uint32_t a = 0; a < p->cpu->rom_len; a += 8) {
        printf(" %04x", a);
        for (uint32_t i = a; i < a + 8 && i < p->cpu->rom_len; i++) printf(" %04x", p->cpu->rom[i]);
        printf("\n");
    }
}

int main(int argc, char **argv)
{
    const char *slash = strrchr(argv[0], '/'), *only = NULL;
    tool = slash ? slash + 1 : argv[0];
    bool d = false, text = false, lines = false, f = false, h = false, t = false, s = false;
    Format format = FMT_AUTO;
    int c;
    while ((c = getopt(argc, argv, "dDSlfhtsxj:F:")) != -1)
        switch (c) {
        case 'D': case 'd': d = true; break;
        case 'S': d = text = true; break;
        case 'l': d = lines = true; break;
        case 'f': f = true; break;
        case 'h': h = true; break;
        case 't': t = true; break;
        case 'x': f = h = t = true; break;
        case 's': s = true; break;
        case 'j': d = true; only = optarg; break;
        case 'F': format = format_by_name(optarg); break;
        default: usage(stderr); return 1;
        }
    if (optind == argc || !(d || f || h || t || s)) { usage(stderr); return 1; }
    for (int i = optind; i < argc; i++) {
        Program p = load_program(argv[i], format);
        printf("\n%s:     file format %s\n", argv[i], p.elf ? "elf32-hack" : "hack");
        if (f) printf("%u words of ROM, start address 0, %s\n", p.cpu->rom_len,
                      p.map && p.map->nunits ? "with debug information" : "no debug information");
        if (h) headers(&p);
        if (t) symbol_table(&p);
        if (s) contents(&p);
        if (d) disassemble(&p, only, lines, text);
    }
    return 0;
}
