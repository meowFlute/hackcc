#ifndef HACK_H
#define HACK_H

#define HACK_SCREEN_BASE 16384U
#define HACK_SCREEN_WORDS 8192U
#define HACK_KBD_ADDRESS 24576U

#define HACK_SCREEN ((volatile unsigned int *)HACK_SCREEN_BASE)
#define HACK_KBD ((volatile const unsigned int *)HACK_KBD_ADDRESS)

void hack_putc(int ch);
int hack_getkey(void);
void hack_screen_clear(void);

/* The text cursor: 64 columns, 32 rows. */
void hack_cursor(int column, int row);
int hack_column(void);
int hack_row(void);
/* Exchange black and white in the cell at the cursor. */
void hack_invert(void);

/* Continue on another stack: save the state of the caller in *from and load
 * the one in *to. To start a function on a new stack, let stack[0] be its
 * address - 1 and to->sp = stack + 1; it must not return. */
struct hack_context {
	unsigned int sp, frame, saved[5];
};
void hack_switch(struct hack_context *from, struct hack_context *to);

#endif
