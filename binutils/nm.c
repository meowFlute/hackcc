/* hack-nm, hack-size and hack-addr2line, by the name it is called with. */
#include "tool.h"

#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static bool by_size, numeric;

static int compare(const void *a, const void *b)
{
    const ElfSymbol *x = a, *y = b;
    if (by_size && x->size != y->size) return x->size < y->size ? -1 : 1;
    if ((numeric || by_size) && x->value != y->value) return x->value < y->value ? -1 : 1;
    return strcmp(x->name, y->name);
}

static void nm(const char *path, bool sizes)
{
    ElfFile *e = open_elf(path);
    if (!e->nsymbols) { fprintf(stderr, "%s: %s: no symbols\n", tool, path); return; }
    qsort(e->symbols, (size_t)e->nsymbols, sizeof *e->symbols, compare);
    for (int i = 0; i < e->nsymbols; i++) {
        const ElfSymbol *s = &e->symbols[i];
        bool ram;
        uint32_t w = hackelf_word(s->value, &ram);
        if (!*s->name || s->type == STT_SECTION || s->type == STT_FILE) continue;
        char type = s->shndx == SHN_ABS ? 'a' : ram ? 'b' : 't';
        if (s->bind != STB_LOCAL) type = (char)(type - 'a' + 'A');
        printf("%04x ", w);
        if (sizes || by_size) printf("%04x ", s->size / 2);
        printf("%c %s\n", type, s->name);
    }
    hackelf_close(e);
}

static void size(const char *path)
{
    Program p = load_program(path, FMT_AUTO);
    uint32_t bss = 0, debug = 0;
    for (int i = 0; p.elf && i < p.elf->nsections; i++) {
        const ElfSection *s = &p.elf->sections[i];
        if (s->type == SHT_NOBITS) bss += s->size / 2;
        if (!strncmp(s->name, ".debug", 6)) debug += s->size;
    }
    uint32_t text = p.cpu->rom_len;
    printf("%7u %6.1f%% %7u %6.1f%% %9u  %s\n", text, 100.0 * text / HACK_ROM_WORDS,
           bss, 100.0 * bss / (HACK_SCREEN - 16), debug, path);
}

static void addr2line(const char *path, int n, char **args, bool functions)
{
    Program p = load_program(path, FMT_AUTO);
    for (int i = 0; i < n; i++) {
        uint32_t word = (uint32_t)strtoul(args[i], NULL, 0), line, offset;
        const char *file;
        if (functions) {
            const ElfSymbol *s = symbol_at(p.elf, word, &offset);
            printf("%s\n", s ? s->name : "??");
        }
        if (p.map && word < HACK_ROM_WORDS && hackmap_line(p.map, (uint16_t)word, &file, &line))
            printf("%s:%u\n", file, line);
        else
            printf("??:0\n");
    }
}

int main(int argc, char **argv)
{
    const char *slash = strrchr(argv[0], '/'), *file = NULL;
    tool = slash ? slash + 1 : argv[0];
    bool is_size = strstr(tool, "size") != NULL, is_a2l = strstr(tool, "addr2line") != NULL;
    bool sizes = false, functions = false;
    int c;
    while ((c = getopt(argc, argv, is_size ? "h" : is_a2l ? "e:fh" : "nSsh")) != -1)
        switch (c) {
        case 'n': numeric = true; break;
        case 'S': sizes = true; break;
        case 's': by_size = true; break;
        case 'e': file = optarg; break;
        case 'f': functions = true; break;
        default:
            fprintf(c == 'h' ? stdout : stderr,
                    is_size ? "usage: %s FILE...\nSizes in words, and the share of ROM and RAM used.\n"
                    : is_a2l ? "usage: %s [-f] -e FILE WORD_ADDRESS...\n  -f   also print the function\n"
                    : "usage: %s [-n] [-S] [-s] FILE.elf...\nWord addresses; t: ROM, b: RAM, upper case: global.\n"
                      "  -n   sort by address\n  -S   print sizes\n  -s   sort by size\n", tool);
            return c != 'h';
        }
    if (is_a2l) {
        if (!file) die("-e FILE is required");
        addr2line(file, argc - optind, argv + optind, functions);
        return 0;
    }
    if (optind == argc) die("no input files");
    if (is_size) printf("   text (of 32K)     bss (of 16K)     debug  filename\n");
    for (int i = optind; i < argc; i++) {
        if (is_size) size(argv[i]);
        else {
            if (argc - optind > 1) printf("%s%s:\n", i > optind ? "\n" : "", argv[i]);
            nm(argv[i], sizes);
        }
    }
    return 0;
}
