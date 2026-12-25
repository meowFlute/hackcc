/* dbgvars.c -- print what the debugger shows for the local variables whenever a
 * program gets to another source line.  Used to compare optimization levels.
 *
 *   dbgvars prog.hack|prog.elf [max cycles]
 *
 * Output: "C <activation> <function>" when a function is entered, and
 * "L <activation> <line> name=value ..." at each line.  Values without an
 * address in them only; ? stands for variables without a known value.
 */
#include "hackvar.h"
#include "hackelf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEPTH 200

int main(int argc, char **argv)
{
    char err[300], path[1000];
    Hack *h = hack_new(NULL);
    if (argc < 2 || !h || hack_load_file(h, argv[1], err, sizeof err) < 0) return 1;
    snprintf(path, sizeof path, "%s%s", argv[1], hackelf_is(argv[1]) ? "" : ".map");
    HackMap *m = hackmap_load(path, err, sizeof err);
    if (!m) { fprintf(stderr, "%s\n", err); return 1; }
    long max = argc > 2 ? atol(argv[2]) : 3000000;

    struct { uint16_t entry; int id; } stack[DEPTH];
    int depth = 0, nid = 0;
    const char *last_file = NULL;
    uint32_t last_line = 0;
    int last_id = -1;
    HackStatus st = HACK_OK;
    for (long i = 0; i < max && st == HACK_OK; i++, st = hack_step(h)) {
        const char *file;
        uint32_t line;
        HackFrame f, up;
        if (!hackmap_line(m, h->pc, &file, &line) || !hackframe_top(m, h, &f)) continue;
        bool entered = f.func->addr == h->pc &&
                       !(depth && stack[depth - 1].entry == f.entry);
        while (depth && stack[depth - 1].entry > f.entry) depth--;
        if (entered || !depth) {
            if (depth == DEPTH) break;
            stack[depth].entry = f.entry;
            stack[depth++].id = nid;
            printf("C %d %s\n", nid++, hackmap_c_name(f.func->name));
            /* the caller chain must agree with the calls seen */
            int n = 0;
            for (up = f; hackframe_caller(m, h, &up, &up); ) n++;
            if (n != depth - 1) { printf("BAD BACKTRACE %d for %d\n", n, depth - 1); return 2; }
        }
        int id = stack[depth - 1].id;
        if (!entered && file == last_file && line == last_line && id == last_id) continue;
        last_file = file; last_line = line; last_id = id;
        printf("L %d %u", id, line);
        const char *name;
        HackValue v;
        bool visible;
        for (int n = 0; hackvar_local(m, h, &f, n, &name, &v, &visible); n++) {
            char text[600];
            if (!visible) continue;
            if (strchr(v.type, '*')) continue;
            hackvar_format(m, h, &v, false, text, sizeof text);
            if (v.kind == HV_UNSET || v.kind == HV_GONE) strcpy(text, v.kind == HV_UNSET ? "?u" : "?o");
            for (char *p = text; *p; p++) if (*p == ' ') *p = '_';
            printf(" %s#%d=%s", name, n, text);
        }
        printf("\n");
    }
    printf("END %d\n", st);
    hackmap_free(m);
    hack_free(h);
    return 0;
}
