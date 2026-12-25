/*
 * The Hack code generator.
 *
 * gen.c turns the expression trees of a function into Hack instructions that
 * work on any number of `cells`: words of RAM with a fixed address. alloc.c
 * gives each cell one of the registers in RAM[2-15] or a place on the stack,
 * opt.c improves the instructions before and after that, emit.c prints them.
 *
 * SP is the only base register. The depth of the stack is known everywhere, so
 * a word of the frame is at a known distance below SP; LCL is not used.
 */
#ifndef HACK_H
#define HACK_H

#include "pass2.h"

/* What an A-instruction loads. */
enum { O_CONST, O_SYM, O_LABEL, O_CELL, O_FRAME };
struct opnd {
	int kind;
	int val;	/* constant, offset, label, cell, or place in the frame */
	char *sym;
};

enum { TO_A = 1, TO_D = 2, TO_M = 4 };
enum { JGT = 1, JEQ, JGE, JLT, JNE, JLE, JMP };

/* Computations. With `A` they work on A, or on M if TO the CM variant. */
enum {
	C_0, C_1, C_M1, C_D, C_A, C_NOTD, C_NOTA, C_NEGD, C_NEGA, C_DINC,
	C_AINC, C_DDEC, C_ADEC, C_DADDA, C_DSUBA, C_ASUBD, C_DANDA, C_DORA,
	C_MEM			/* added: the operand is M, not A */
};
#define IS_MEM(c)	((c) >= C_MEM)
#define BASE(c)		((c) % C_MEM)
extern const char *comp_name[];
extern const char comp_uses[];	/* TO_A: the operand A or M, TO_D: D */

enum {
	I_A,		/* A = op */
	I_C,		/* dest = comp; jump */
	I_LABEL,	/* op.val */
	I_CALL,		/* C function op, or the one in RAM[2] */
	I_HELP,		/* runtime helper op */
	I_PUSH,		/* RAM[SP++] = comp: D, 0, 1 or -1 */
	I_POP,		/* SP -= op.val */
	I_TABLE,	/* go to table[D] */
	I_RET,
	I_LOC,		/* source line op.val */
	I_VAL		/* something about variable `var`, see where.c */
};
#define IS_NOTE(i)	((i)->kind == I_LOC || (i)->kind == I_VAL)
enum { V_SET, V_LOST, V_STORED, V_KILL };

struct ins {
	struct ins *next, *prev;
	short kind, comp, dest, jump;
	short vol;		/* touches volatile memory */
	short reached;		/* see unreachable() */
	short live_d;		/* D is needed afterwards */
	struct opnd op;
	unsigned uses;		/* I_HELP, I_RET: registers read */
	int back;		/* I_CALL, I_HELP: return label */
	int *table, n;		/* I_VAL: n words of value */
	int weight;		/* how often it runs, estimated */
	struct opnd *at;	/* what A holds before it, if known */
	int copy;		/* store of a copy of this cell, if not 0 */
	int var;		/* 1 + variable: I_VAL, or a store that is part
				 * of an assignment to it */
	int line;		/* set in debug_function() */
	short what;		/* V_... */
	short value[2];		/* V_SET: the constant it is set to */
	short first;		/* V_SET: a parameter leaves its place */
};

/* RAM[0-15] are cells 0-15; cells from 16 on get their place in alloc.c. */
#define FIRST_CELL	16
#define HELPER_CLOBBERS	0x221cu		/* RAM[2,3,4,9,13] */
#define CALL_CLOBBERS	0x23fcu		/* those and RAM[5-8] */

extern struct ins code;			/* list head */
extern int ncells;
extern int frame_size;			/* words of the frame */
extern int *places;			/* of cells that got no register */
extern int hack_opt, lineno;
extern int saved_regs[16];		/* frame place of the register, or -1 */

struct ins *add_after(struct ins *, int kind);
struct ins *del(struct ins *);		/* returns the one before */
struct ins *following(struct ins *);	/* skipping I_LOC */
int same_op(struct opnd *, struct opnd *);
int new_cell(void);
int new_label(void);
void *zalloc(size_t);			/* freed after the function */

void find_operands(void);		/* set .at */
void optimize(int allocated);
void dead_code(void);
void set_live_d(void);
void allocate(void);
int final_cell(int);			/* register, or cell with a place */
int temp_cells(int temp, int *lo, int *hi);
void check_stored(void);
void debug_function(void), debug_start(void);
void debug_at(struct ins *), debug_after(struct ins *);
void emit_function(struct interpass_prolog *);

/* Liveness of cells and, as cell 1, of D. Not unsigned long: Windows has 32 bits there. */
typedef unsigned long long setword;	/* 64 members of a set */
struct block {
	struct ins *first, *last;
	int *succ, nsucc;
	setword *in, *out, *use, *def;
};
extern struct block *blocks;
extern int nblocks, set_words;
void liveness(void);
void step_back(struct ins *, setword *live);
#define D_CELL		1
#define HAS(s, i)	((s)[(i) / 64] >> (i) % 64 & 1)
#define SET(s, i)	((s)[(i) / 64] |= (setword)1 << (i) % 64)
#define CLR(s, i)	((s)[(i) / 64] &= ~((setword)1 << (i) % 64))

#endif
