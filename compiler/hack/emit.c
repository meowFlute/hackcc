/* Print the instructions, with everything on the stack relative to SP. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hack.h"
#include "debug.h"

extern char *ftitle;
static int depth;		/* of the stack, from SP on entry */
static int at_place, at_valid;	/* A is the address of this place */

/* Print lines, but not an @SP when A is 0 already. */
static void
out(const char *format, ...)
{
	static int at_sp;
	char buf[1000], *s, *end;
	va_list ap;

	va_start(ap, format);
	vsnprintf(buf, sizeof buf, format, ap);
	va_end(ap);
	for (s = buf; (end = strchr(s, '\n')) != NULL; s = end + 1) {
		*end = 0;
		if (at_sp && strcmp(s, "@SP") == 0)
			continue;
		printf("%s\n", s);
		if (*s == '.')
			continue;
		if (*s == '@')
			at_sp = strcmp(s, "@SP") == 0;
		else if (*s == '(' || strchr(s, ';') ||
		    (strchr(s, '=') && memchr(s, 'A', strchr(s, '=') - s)))
			at_sp = 0;
	}
}

static void
say_depth(void)
{
	out(".sp %d\n", depth);
}

/* SP += n */
static void
move_sp(int n, int live_d)
{
	int k = abs(n);

	if (n == 0)
		return;
	if (k <= 3 || live_d) {
		out("@SP\n");
		while (k--) {
			out("%s\n", n > 0 ? "M=M+1" : "M=M-1");
			depth += n > 0 ? 1 : -1;
			say_depth();
		}
	} else {
		out("@%d\nD=A\n@SP\n", k);
		out("%s\n", n > 0 ? "M=D+M" : "M=M-D");
		depth += n;
		say_depth();
	}
	at_valid = 0;
}

/* A = address of a place in the frame */
static void
address(int pos, int live_d)
{
	int n = depth - pos, k;

	k = at_valid ? pos - at_place : 1000;
	if (abs(k) <= 2 || (abs(k) <= n && abs(k) < 5)) {
		for (; k > 0; k--)
			out("A=A+1\n");
		for (; k < 0; k++)
			out("A=A-1\n");
	} else if (n > 3 && !live_d)
		out("@SP\nD=M\n@%d\nA=D-A\n", n);
	else if (n > 12)
		out("@__hack_v_t0\nM=D\n@SP\nD=M\n@%d\nD=D-A\n"
		    "@__hack_v_t1\nM=D\n@__hack_v_t0\nD=M\n@__hack_v_t1\n"
		    "A=M\n", n);
	else if (n <= 0) {
		out("@SP\n");
		out("A=M\n");
		while (n++ < 0)
			out("A=A+1\n");
	} else {
		out("@SP\n");
		out("A=M-1\n");
		while (--n > 0)
			out("A=A-1\n");
	}
	at_place = pos;
	at_valid = 1;
}

static void
print_c(struct ins *i)
{
	static const char *jumps[] = { "", ";JGT", ";JEQ", ";JGE", ";JLT",
	    ";JNE", ";JLE", ";JMP" };
	static const char *dests[] = { "", "A=", "D=", "AD=", "M=", "AM=",
	    "MD=", "AMD=" };
	char buf[8];
	int k;

	strcpy(buf, comp_name[BASE(i->comp)]);
	if (IS_MEM(i->comp)) {
		for (k = 0; buf[k]; k++)
			if (buf[k] == 'A')
				buf[k] = 'M';
	}
	out("%s%s%s\n", dests[i->dest], buf, jumps[i->jump]);
	if ((i->dest & TO_A) || i->jump == JMP)
		at_valid = 0;
}

static void
leave(void)
{
	int k, n;

	for (k = 0; k < 16; k++)
		if (saved_regs[k] >= 0) {
			address(saved_regs[k], 0);
			out("D=M\n@%d\nM=D\n", k);
			at_valid = 0;
		}
	n = depth;
	if (hack_opt == 2 || n == 0) {
		move_sp(-n, 0);
		out("@SP\nAM=M-1\n");
	} else if (n < 3) {
		out("@SP\n");
		while (n--) {
			out("M=M-1\n");
			depth--;
			say_depth();
		}
		out("AM=M-1\n");
	} else
		out("@%d\nD=A\n@SP\nAM=M-D\n", n + 1);
	out(".sp -1\nA=M\n0;JMP\n");
}

static void
push(int comp, int reuse)
{
	if (reuse)
		out("@SP\nA=M-1\n");
	else {
		out("@SP\nAM=M+1\nA=A-1\n");
		depth++;
	}
	out("M=%s\n", comp_name[comp]);
	if (!reuse)
		say_depth();
}

static void
print(struct ins *i)
{
	struct ins *j;
	int n;

	switch (i->kind) {
	case I_LOC:
		out(".loc %d %s\n", i->op.val, ftitle);
		return;
	case I_LABEL:
		out("(.L%d)\n", i->op.val);
		at_valid = 0;
		return;
	case I_C:
		print_c(i);
		return;
	case I_PUSH:
		push(i->comp, i->op.val);
		at_valid = 0;
		return;
	case I_POP:
		move_sp(-i->op.val, i->live_d);
		return;
	case I_CALL:
	case I_HELP:
		out("@.L%d\nD=A\n", i->back);
		if (i->kind == I_CALL)
			out("@SP\nAM=M+1\nA=A-1\nM=D\n");
		out("@%s\n0;JMP\n(.L%d)\n", i->op.sym, i->back);
		at_valid = 0;
		return;
	case I_TABLE:
		out("@__hack_v_t0\nM=D\nD=D+M\n@.L%d\nA=D+A\n0;JMP\n(.L%d)\n",
		    i->back, i->back);
		for (n = 0; n < i->n; n++)
			out("@.L%d\n0;JMP\n", i->table[n]);
		at_valid = 0;
		return;
	case I_RET:
		leave();
		return;
	case I_VAL:
		return;
	case I_A:
		break;
	}
	switch (i->op.kind) {
	case O_CONST:
		out("@%d\n", i->op.val);
		break;
	case O_SYM:
		if (i->op.val)
			out("@%s%+d\n", i->op.sym, i->op.val);
		else
			out("@%s\n", i->op.sym);
		break;
	case O_LABEL:
		/* A may have it from the jump before. */
		j = i;
		do
			j = j->prev;
		while (IS_NOTE(j));
		if (!(j->kind == I_C && j->jump && j->jump != JMP &&
		    !(j->dest & TO_A) && same_op(&j->prev->op, &i->op) &&
		    j->prev->kind == I_A))
			out("@.L%d\n", i->op.val);
		break;
	case O_CELL:
		if (i->op.val == 0)
			out("@SP\n");
		else if (i->op.val < FIRST_CELL)
			out("@%d\n", i->op.val);
		else {
			address(places[i->op.val], i->live_d);
			return;
		}
		break;
	case O_FRAME:
		/* D = address */
		j = following(i);
		n = depth - i->op.val;
		if (j->kind == I_C && j->comp == C_A && j->dest == TO_D &&
		    following(j)->kind != I_C && !at_valid && n > 0) {
			if (n <= 2) {
				out("@SP\nD=M-1\n");
				if (n == 2)
					out("D=D-1\n");
			} else
				out("@SP\nD=M\n@%d\nD=D-A\n", n);
			at_valid = 0;
			j->kind = I_LOC;	/* it is done */
			j->op.val = -1;
			return;
		}
		address(i->op.val, i->live_d);
		return;
	}
	at_valid = 0;
}

/* Number the labels, different from those of other functions. */
static void
number_labels(void)
{
	static int last;
	struct ins *i;
	int *number = zalloc((new_label() + 1) * sizeof *number), n;

#define NUMBER(l) ((l) = number[l] ? number[l] : (number[l] = ++last))
	for (i = code.next; i != &code; i = i->next) {
		if (i->kind == I_LABEL || (i->kind == I_A && i->op.kind ==
		    O_LABEL))
			NUMBER(i->op.val);
		if (i->kind == I_CALL || i->kind == I_HELP || i->kind ==
		    I_TABLE)
			NUMBER(i->back);
		for (n = 0; i->kind == I_TABLE && n < i->n; n++)
			NUMBER(i->table[n]);
	}
}

static void
same_depth(int *at, int label, int sp)
{
	if (at[label] && at[label] != sp + 1)
		cerror("the stack is %d or %d deep at a label", at[label] - 1,
		    sp);
	at[label] = sp + 1;
}

/*
 * The depth is counted from the top to the bottom of the function, so a jump
 * has to find it as it is counted at its label. If a pass broke that, the code
 * would use wrong places in the frame.
 */
static void
check_depth(void)
{
	struct ins *i;
	int n, sp = 0;
	int *at = zalloc((new_label() + 1) * sizeof *at);  /* 1 + depth, or 0 */

	for (i = code.next; i != &code; i = i->next) {
		if (i->kind == I_PUSH && !i->op.val)
			sp++;
		else if (i->kind == I_POP)
			sp -= i->op.val;
		else if (i->kind == I_LABEL || (i->kind == I_A &&
		    i->op.kind == O_LABEL))
			same_depth(at, i->op.val, sp);
		for (n = 0; i->kind == I_TABLE && n < i->n; n++)
			same_depth(at, i->table[n], sp);
	}
}

void
emit_function(struct interpass_prolog *ipp)
{
	struct ins *i;
	int k;

	if (hack_opt)
		set_live_d();
	else
		for (i = code.next; i != &code; i = i->next)
			i->live_d = 1;
	debug_return_type(ipp->ipp_name);
	out(".func %s %s\n(%s)\n", ipp->ipp_name,
	    ipp->ipp_vis ? "global" : "static", ipp->ipp_name);
	debug_function();
	check_depth();
	number_labels();
	depth = 0;
	at_valid = 0;
	say_depth();
	i = code.next;
	debug_start();
	/* The code that sets up the frame and moves parameters */
	out(".loc %d %s\n", function_line, ftitle);
	move_sp(frame_size, 0);
	for (k = 0; k < 16; k++)
		if (saved_regs[k] >= 0) {
			out("@%d\nD=M\n", k);
			at_valid = 0;
			address(saved_regs[k], 1);
			out("M=D\n");
			out(".save %d %d\n", k, saved_regs[k]);
		}
	for (; i != &code; i = i->next)
		if (i->kind != I_LOC || i->op.val >= 0) {
			debug_at(i);
			print(i);
			debug_after(i);
		}
}
