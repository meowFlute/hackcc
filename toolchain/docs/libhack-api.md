# `libhack` API — v0.1

**Status:** Implemented in `toolchain/runtime/` and tested. A program contains only the
functions that it uses. The console functions share `hack_console.c`, so that
`hack_screen_clear` can reset the cursor of `hack_putc`.

`libhack` supplements a freestanding C89 core. It does not provide a hosted
environment or claim hosted C89 library conformance.

## Headers and scope

- `<hack.h>` declares Hack MMIO and screen/keyboard console helpers.
- `<libhack.h>` declares selected memory/string and allocation routines.
- These are custom headers. Do not ship partial `<stdio.h>`, `<stdlib.h>`, or
  `<string.h>` headers under the v0.1 contract.
- The C89 freestanding headers are separately specified in
  [the conformance profile](c89-conformance.md).
- v0.1 does not promise `printf`, `snprintf`, standard streams, files, a
  filesystem, processes, `math.h`, `calloc`, or `realloc`.

The APIs below use C89 types: `size_t` is `unsigned int` and one C byte is one
16-bit Hack word.

## `<hack.h>`

The header provides these address constants and MMIO objects:

```c
#define HACK_SCREEN_BASE 16384U
#define HACK_SCREEN_WORDS 8192U
#define HACK_KBD_ADDRESS 24576U

#define HACK_SCREEN ((volatile unsigned int *)HACK_SCREEN_BASE)
#define HACK_KBD ((volatile const unsigned int *)HACK_KBD_ADDRESS)

void hack_putc(int ch);
int hack_getkey(void);
void hack_screen_clear(void);
```

The integer-to-pointer expressions above are target-defined conversions.
`HACK_SCREEN` denotes an implementation-provided array of 8192 volatile
`unsigned int` words at RAM[16384..24575]. `HACK_KBD` denotes one
implementation-provided `volatile const unsigned int` object at RAM[24576].
Pointer arithmetic within the screen array is defined; the keyboard object is
one word only. These are MMIO objects, not static/heap/stack allocations.

### Volatile access rules

Each scalar volatile read or write of one of these 16-bit objects causes
exactly one corresponding Hack RAM access. The compiler MUST NOT elide, cache,
combine, or invent such accesses. Ordering follows C89 sequence-point rules.
Volatile accesses are not atomic.

### Screen layout

- 512 by 256 pixels, 32 words per row, 16 pixels per word.
- Bit 0 is the leftmost pixel in each word.
- A set bit is a black/lit pixel; a cleared bit is white/blank.
- Text uses a 64-column by 32-row grid of 8 by 8 cells. Exact glyph bitmaps
  are a `libhack` implementation detail; cell dimensions and placement are
  fixed.

### Console functions

`hack_putc(int ch)` writes one code point to the current text cursor:

- Printable ASCII 0x20..0x7e draws its glyph, replacing the whole cell.
- A negative value or value above 0x7f draws `?`.
- `'\n'` moves to column zero of the next row, then applies normal scrolling
  if needed. This matches C's new-line character semantics.
- `'\r'` sets the column to zero on the current row.
- `'\b'` moves back one cell (wrapping to the preceding row if needed) and
  erases it. At cursor (0,0), it does nothing.
- `'\t'` advances to the next 8-column stop, using normal wrapping/scrolling.
- Other C0 control codes, including NUL, are ignored.
- DEL (`0x7f`) is ignored.
- Writing past column 63 wraps to column zero of the next row.
- Advancing past row 31 scrolls the text area up by one row and clears the
  newly exposed bottom row.

`hack_screen_clear(void)` writes zero to all 8192 screen words and resets the
text cursor to (column 0, row 0).

`hack_getkey(void)` is nonblocking and returns the current raw Hack keyboard
register value as an `int`; it returns 0 when idle. Repeated calls while a key
is held may return the same keycode. It does not synthesize key-down events,
debounce, or implement key repeat. Keycodes follow the nand2tetris Hack
keyboard mapping.

The C runtime initializes the console cursor but does not clear the screen
unless the program calls `hack_screen_clear`.

### Cursor and stacks

`hack_cursor(column, row)`, `hack_column()` and `hack_row()` set and read the text
cursor (64 columns, 32 rows); `hack_invert()` exchanges black and white in its cell.

`hack_switch(&from, &to)` saves the caller's stack and callee-saved registers and
continues with others, which is all that cooperative processes need; `proc.c` in hackos
uses it, and `hack.h` tells how to start a function on a new stack.

## `<hackpad.h>`

`hack_pad()` returns the buttons of a SNES controller that are down. All twelve are
in one keyboard word: bit 15 is set, bits 0-11 are B, Y, Select, Start, up, down,
left, right, A, X, L, R. Without a controller it translates keys.

## `<libhack.h>`

The v0.1 subset is:

```c
void *memcpy(void *dest, const void *src, size_t n);
void *memset(void *dest, int value, size_t n);
size_t strlen(const char *s);
int strcmp(const char *s1, const char *s2);

void *malloc(size_t size);
void free(void *ptr);
```

These declarations use standard C library names for selected functions, with
the specified C89 semantics, but do not make `libhack` a hosted library or
provide `<string.h>` or `<stdlib.h>`. Those standard-library identifiers remain
reserved for external linkage in this C89 profile. A user definition that
overrides one of them is not strictly conforming; if the toolchain chooses to
support such overrides, that is an extension. Compiler-generated block copies,
aggregate initialization, and zero-fill use private `__hack_` helpers or inline
code and do not depend on these public names.

- `n`, `size`, and string lengths count 16-bit C bytes/words.
- `memcpy` has undefined behavior for overlapping source and destination.
- `memset` converts `value` to `unsigned char` (a 16-bit C byte).
- `strcmp` compares the first differing elements as `unsigned char` values,
  not signed `char`.
- `strlen` counts elements up to, but not including, the zero terminator.
- All allocated pointers are aligned to one word, sufficient for every
  v0.1 type.
- `malloc(0)` returns `NULL`; allocation failure returns `NULL`.
- `free(NULL)` has no effect. Passing any other pointer not returned by the
  allocator, or freeing it twice, has undefined behavior.

`malloc` takes the first free block that is large enough and returns the rest of it to
the list. `free` joins a block with free neighbours, and gives the lowest one back to the
room between heap and stack. A block costs one word more than its size. `malloc` keeps
256 words free above the live `SP`; a stack that grows further than that later on
overwrites the heap.

## Keyboard/MMIO boundaries

The screen occupies RAM[16384..24575]; the keyboard is RAM[24576]. The
keyboard is read-only. General C objects and allocations do not use either
range. RAM[0..15] remains private ABI state and is not exposed by `libhack`.
