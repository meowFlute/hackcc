/* hack.h -- A Hack machine's state, reading programs into its ROM, and
 * disassembly.  Running them is up to an emulator.
 *
 * Memory map (RAM, 16-bit words):
 *   0 .. 16383      data RAM (R0-R15, SP/LCL/ARG/THIS/THAT, statics, heap, stack)
 *   16384 .. 24575  screen: 512x256 1-bit, 32 words per row, LSB = leftmost pixel
 *   24576           keyboard (read-only; whoever drives the keyboard writes it)
 */
#ifndef HACK_H
#define HACK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HACK_ROM_WORDS 32768
#define HACK_RAM_WORDS 24577            /* 0..24575 plus the keyboard word */
#define HACK_SCREEN    16384
#define HACK_KBD       24576
#define HACK_SCREEN_W  512
#define HACK_SCREEN_H  256

typedef struct Hack {
    uint16_t  rom[HACK_ROM_WORDS];
    uint32_t  rom_len;                  /* number of loaded instructions        */
    uint16_t *ram;                      /* HACK_RAM_WORDS entries               */
    bool      ram_owned;
    uint16_t  pc, a, d;
    uint64_t  cycles;
} Hack;

/* shared_ram may be NULL (private RAM) or caller-owned memory of
 * HACK_RAM_WORDS words, e.g. a shared-memory block for a separate screen viewer. */
Hack *hack_new(uint16_t *shared_ram);
void  hack_free(Hack *h);

/* Load a program into ROM.  The format is recognized by the contents: an ELF
 * executable (see hackelf.h), Intel HEX (big-endian words at twice their
 * address), or a file of ascii 16-bit words.  The latter tolerates blank lines, // comments,
 * "(LABEL)" lines, an "addr:" prefix and spaces inside a word, so the output of
 * `hackasm.py dis` loads too.  Returns the instruction count, or -1 with a
 * message in err. */
int   hack_load_file(Hack *h, const char *path, char *err, size_t errlen);

/* Load a raw big-endian binary image containing consecutive 16-bit words.
 * Returns the instruction count, or -1 with a message in err. */
int   hack_load_binary_file(Hack *h, const char *path, char *err, size_t errlen);

/* The mnemonic of an instruction, as in "@17" and "AM=M-1;JNE", or NULL if it
 * is none of those with a name. */
const char *hack_disasm(uint16_t word, char *buf, size_t len);

#endif
