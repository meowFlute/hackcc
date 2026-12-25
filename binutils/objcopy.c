/* hack-objcopy, and hack-strip if it is called by that name: convert programs
 * between formats, or remove debug information. */
#include "tool.h"

#include <errno.h>
#include <getopt.h>
#include <stdlib.h>
#include <string.h>

static void usage(FILE *f)
{
    if (strstr(tool, "strip"))
        fprintf(f, "usage: %s [-g] [-o OUTPUT] FILE...\n"
                   "  -g, --strip-debug   remove only the debug information, not the symbols\n", tool);
    else
        fprintf(f, "usage: %s [-I FORMAT] [-O FORMAT] [-g|-S] INPUT OUTPUT\n"
                   "  -O FORMAT   output format; the default goes by the name of OUTPUT, or is INPUT's\n"
                   "  -I FORMAT   input format; needed only for 'binary'\n"
                   "  -g          remove the debug information\n"
                   "  -S          remove debug information and symbols\n"
                   "formats:\n"
                   "  elf32-hack  ELF with symbols and DWARF, from INPUT or INPUT.map\n"
                   "  ihex        Intel HEX: big-endian words at twice their ROM address\n"
                   "  hack        a line of 16 binary digits per word\n"
                   "  binary      big-endian words\n"
                   "  verilog     four hex digits per word, for $readmemh\n", tool);
}

static void write_words(const char *path, Format format, const uint16_t *rom, uint32_t n)
{
    FILE *f = fopen(path, format == FMT_BINARY ? "wb" : "w");
    if (!f) die("%s: %s", path, strerror(errno));
    for (uint32_t i = 0; i < n; i++) {
        if (format == FMT_HACK) {
            for (int b = 15; b >= 0; b--) fputc('0' + (rom[i] >> b & 1), f);
            fputc('\n', f);
        } else if (format == FMT_VERILOG) {
            fprintf(f, "%04x\n", rom[i]);
        } else if (format == FMT_BINARY) {
            fputc(rom[i] >> 8, f);
            fputc(rom[i] & 0xFF, f);
        } else if (i % 8 == 0) {
            uint32_t count = n - i < 8 ? n - i : 8;
            unsigned sum = 2 * count + (2 * i >> 8) + (2 * i & 0xFF);
            fprintf(f, ":%02X%04X00", 2 * count, 2 * i);
            for (uint32_t k = i; k < i + count; k++) {
                fprintf(f, "%04X", rom[k]);
                sum += (rom[k] >> 8) + (rom[k] & 0xFF);
            }
            fprintf(f, "%02X\n", -sum & 0xFF);
        }
    }
    if (format == FMT_IHEX) fputs(":00000001FF\n", f);
    bool bad = ferror(f);
    if (fclose(f) || bad) die("%s: write error", path);
}

static Format by_extension(const char *path)
{
    static const struct { const char *ext; Format f; } known[] = {
        {".elf", FMT_ELF}, {".hex", FMT_IHEX}, {".ihex", FMT_IHEX}, {".hack", FMT_HACK},
        {".bin", FMT_BINARY}, {".mem", FMT_VERILOG},
    };
    const char *dot = strrchr(path, '.');
    for (size_t i = 0; dot && i < sizeof known / sizeof known[0]; i++)
        if (!strcmp(known[i].ext, dot)) return known[i].f;
    return FMT_AUTO;
}

static void strip(const char *in, const char *out, bool all)
{
    char err[600];
    ElfFile *e = open_elf(in);
    if (!hackelf_strip(e, out, all, err, sizeof err)) die("%s", err);
    hackelf_close(e);
}

int main(int argc, char **argv)
{
    const char *slash = strrchr(argv[0], '/'), *output = NULL;
    static const struct option options[] = {
        {"input-target", 1, 0, 'I'}, {"output-target", 1, 0, 'O'}, {"strip-debug", 0, 0, 'g'},
        {"strip-all", 0, 0, 'S'}, {"help", 0, 0, 'h'}, {0, 0, 0, 0}
    };
    tool = slash ? slash + 1 : argv[0];
    bool stripping = strstr(tool, "strip") != NULL, debug = false, all = false;
    Format from = FMT_AUTO, to = FMT_AUTO;
    int c;
    while ((c = getopt_long(argc, argv, stripping ? "gsSo:h" : "I:O:gSh", options, NULL)) != -1)
        switch (c) {
        case 'I': from = format_by_name(optarg); break;
        case 'O': to = format_by_name(optarg); break;
        case 'g': debug = true; break;
        case 's': case 'S': all = true; break;
        case 'o': output = optarg; break;
        case 'h': usage(stdout); return 0;
        default: usage(stderr); return 1;
        }
    argc -= optind;
    argv += optind;
    if (stripping) {
        if (!argc || (output && argc > 1)) { usage(stderr); return 1; }
        for (int i = 0; i < argc; i++) strip(argv[i], output ? output : argv[i], !debug);
        return 0;
    }
    if (argc != 2) { usage(stderr); return 1; }
    if (from == FMT_AUTO && by_extension(argv[0]) == FMT_BINARY && !hackelf_is(argv[0])) from = FMT_BINARY;
    Program p = load_program(argv[0], from);
    if (to == FMT_AUTO) to = by_extension(argv[1]);
    if (to == FMT_AUTO) to = p.elf ? FMT_ELF : FMT_HACK;
    if (to != FMT_ELF) {
        write_words(argv[1], to, p.cpu->rom, p.cpu->rom_len);
    } else if (p.elf) {
        if (debug || all) {
            strip(argv[0], argv[1], all);
        } else {
            FILE *f = fopen(argv[1], "wb");
            if (!f) die("%s: %s", argv[1], strerror(errno));
            bool ok = fwrite(p.elf->image, 1, p.elf->image_size, f) == p.elf->image_size;
            if (fclose(f) || !ok) die("%s: write error", argv[1]);
        }
    } else {
        char err[600];
        if (!hackelf_write(argv[1], p.cpu->rom, p.cpu->rom_len, all ? NULL : p.map, err, sizeof err))
            die("%s", err);
        if (debug && !all && p.map) strip(argv[1], argv[1], false);
    }
    return 0;
}
