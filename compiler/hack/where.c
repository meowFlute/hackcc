/*
 * Where the variables are, for the debugger, when the code is final.
 *
 * gen.c marks each store that is part of an assignment to a variable (`tag`),
 * and puts an I_VAL after the assignment, V_SET: now the variable has its new
 * value. The optimizer ignores these notes, but keeps them true:
 *
 *   V_LOST	a marked store was here, and was removed as not needed
 *   V_STORED	a marked store of the cell `op` was here, and was removed as the
 *		cell had that value. That holds as long as the cell is needed.
 *   V_KILL	nothing is known about the variable from here on, as different
 *		pieces of code were joined
 *
 * So, a variable has its value in its cell after V_SET if on all ways to there
 * all marked stores were done, and until something else is stored there.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hack.h"
#include "debug.h"

enum {
	S_NEW,			/* this way was not analysed yet */
	S_UNSET,		/* no value yet; a parameter: in its first place */
	S_VALID,
	S_PARTIAL,		/* some marked stores of an assignment done */
	S_BROKEN,		/* and some not */
	S_GONE,
	S_CONST			/* + 2 * index into constants[]; + 1: and valid */
};
#define KNOWN(s)	((s) >= S_CONST)
#define VALID(s)	((s) == S_VALID || (KNOWN(s) && ((s) - S_CONST) % 2))
#define VALUE_OF(s)	(constants[((s) - S_CONST) / 2])

#define FRAME	100000		/* added to places in the frame */

static struct where { int n, at[2]; } *where;
static int *now, **in, nconstants, line;
static struct ins **constants;
static char **shown;

static int
location(struct opnd *o)
{
	if (o->kind == O_FRAME)
		return FRAME + o->val;
	if (o->kind != O_CELL)
		return -1;
	return o->val < FIRST_CELL ? o->val : FRAME + places[o->val];
}

static void
broken(int v)
{
	if (now[v] == S_PARTIAL)
		now[v] = S_BROKEN;
	else if (now[v] == S_VALID)
		now[v] = S_GONE;
	else if (KNOWN(now[v]) && VALID(now[v]))
		now[v]--;
}

/* Something else is stored there. */
static void
overwrite(int at, int tag)
{
	int v, k;

	for (v = 0; v < nvariables; v++) {
		if (v + 1 == tag)
			continue;
		for (k = 0; k < where[v].n; k++)
			if (where[v].at[k] == at)
				broken(v);
		if (now[v] == S_UNSET && variables[v].param &&
		    at >= FRAME + variables[v].place && at < FRAME +
		    variables[v].place + (where[v].n > 1 ? 2 : 1))
			now[v] = S_GONE;
	}
}

static int
constant(struct ins *i)
{
	int k;

	for (k = 0; k < nconstants; k++)
		if (constants[k]->n == i->n && constants[k]->value[0] ==
		    i->value[0] && constants[k]->value[1] == i->value[1])
			return S_CONST + 2 * k;
	constants[nconstants++] = i;
	return S_CONST + 2 * k;
}

static int
in_scope(int v, int at)
{
	return at >= variables[v].first && at <= variables[v].last;
}

/* Is it always in the frame, or static data? */
static int
in_memory(int v)
{
	return where[v].at[0] < 0;
}

static void
step(struct ins *i)
{
	int v = i->var - 1, r;
	unsigned set;

	switch (i->kind) {
	case I_LOC:
		/* a new life at each entry of the block */
		for (v = 0; v < nvariables; v++)
			if (!in_scope(v, i->line))
				now[v] = S_UNSET;
		return;
	case I_A:
		if (i->op.kind != O_FRAME)
			return;
		for (v = 0; v < nvariables; v++)
			if (now[v] == S_UNSET && in_memory(v) &&
			    in_scope(v, i->line) && i->op.val >=
			    variables[v].place && i->op.val <
			    variables[v].place + where[v].n)
				now[v] = S_VALID;
		return;
	case I_C:
		if (!(i->dest & TO_M) || i->at == NULL)
			return;
		if (i->var && now[v] != S_BROKEN)
			now[v] = S_PARTIAL;
		overwrite(location(i->at), i->var);
		return;
	case I_CALL:
	case I_HELP:
		set = i->kind == I_CALL ? CALL_CLOBBERS : HELPER_CLOBBERS;
		for (r = 2; r < 16; r++)
			if (set >> r & 1)
				overwrite(r, 0);
		return;
	case I_VAL:
		break;
	default:
		return;
	}
	switch (i->what) {
	case V_LOST:
		now[v] = S_BROKEN;
		break;
	case V_STORED:
		if (!i->live_d)		/* set below: the cell is needed */
			now[v] = S_BROKEN;
		else if (now[v] != S_BROKEN)
			now[v] = S_PARTIAL;
		break;
	case V_KILL:
		now[v] = S_GONE;
		break;
	case V_SET:
		if (i->n)
			now[v] = constant(i) + (now[v] == S_PARTIAL);
		else if (now[v] == S_PARTIAL)
			now[v] = S_VALID;
		else if (i->first)	/* copied to there from its place */
			now[v] = S_UNSET;
		else
			now[v] = S_GONE;
	}
}

static int
join(int a, int b)
{
	if (a == b || b == S_NEW)
		return a;
	if (a == S_NEW)
		return b;
	if (a == S_PARTIAL || b == S_PARTIAL || a == S_BROKEN || b == S_BROKEN)
		return S_BROKEN;
	if (KNOWN(a) && KNOWN(b) && (a - S_CONST) / 2 == (b - S_CONST) / 2)
		return a < b ? a : b;
	return VALID(a) && VALID(b) ? S_VALID : S_GONE;
}

static int
join_variable(int v, int a, int b)
{
	if (!variables[v].param) {
		if (a == S_UNSET)
			return b == S_NEW ? a : b;
		if (b == S_UNSET)
			return a == S_NEW ? b : a;
	}
	return join(a, b);
}

/* V_STORED holds only for cells that are needed afterwards. */
static void
find_needed(void)
{
	setword *live = zalloc(set_words * sizeof(setword));
	struct ins *i;
	int k;

	for (k = 0; k < nblocks; k++) {
		memcpy(live, blocks[k].out, set_words * sizeof(setword));
		for (i = blocks[k].last; ; i = i->prev) {
			if (i->kind == I_VAL && i->what == V_STORED)
				i->live_d = HAS(live, i->op.val) != 0;
			step_back(i, live);
			if (i == blocks[k].first)
				break;
		}
	}
}

/* Before the cells get registers: later, a register has several uses. */
void
check_stored(void)
{
	struct ins *i;

	find_needed();
	for (i = code.next; i != &code; i = i->next)
		if (i->kind == I_VAL && i->what == V_STORED && !i->live_d)
			i->what = V_LOST;
}

/* Tell the debugger what changed. */
static void
show_variables(void)
{
	char state[60];
	struct variable *v;
	struct where *w;
	int k, n, s;

	for (k = 0; k < nvariables; k++) {
		v = &variables[k];
		w = &where[k];
		s = now[k];
		if (v->symbol || (in_memory(k) && (v->param || w->n == 0 ||
		    s != S_UNSET)))
			s = S_VALID;
		if (!in_scope(k, line))
			strcpy(state, "-");
		else
			state[0] = 0;
		if (state[0])
			;
		else if (v->symbol)
			strcpy(state, "g");
		else if (in_memory(k) && s == S_VALID)
			sprintf(state, "s%d", v->place);
		else if (s == S_UNSET && v->param)
			sprintf(state, "s%d", v->place);
		else if (s == S_UNSET)
			strcpy(state, "u");
		else if (KNOWN(s) && !VALID(s)) {
			n = sprintf(state, "c%d", VALUE_OF(s)->value[0]);
			if (VALUE_OF(s)->n > 1)
				sprintf(state + n, ",%d", VALUE_OF(s)->
				    value[1]);
		} else if (!VALID(s))
			strcpy(state, "o");
		else if (w->at[0] >= FIRST_CELL && (w->n == 1 || w->at[1] ==
		    w->at[0] + 1))
			sprintf(state, "s%d", w->at[0] - FRAME);
		else {
			strcpy(state, "r");
			for (n = 0; n < w->n; n++)
				sprintf(state + strlen(state), "%s%s%d", n ?
				    "," : "", w->at[n] < FIRST_CELL ? "" : "s",
				    w->at[n] < FIRST_CELL ? w->at[n] :
				    w->at[n] - FRAME);
		}
		if (shown[k] == NULL || strcmp(state, shown[k])) {
			strcpy(shown[k] = zalloc(strlen(state) + 1), state);
			printf(".lv %d %s\n", k, state);
		}
	}
}

/* The function's first instruction follows: tell where the parameters are. */
void
debug_start(void)
{
	if (nvariables)
		show_variables();
}

/* The code before i is printed. */
void
debug_at(struct ins *i)
{
	int k;

	if (nvariables == 0)
		return;
	for (k = 0; k < nblocks; k++)
		if (blocks[k].first == i && in[k])
			memcpy(now, in[k], nvariables * sizeof *now);
}

void
debug_after(struct ins *i)
{
	if (nvariables == 0)
		return;
	if (i->kind == I_LOC && i->op.val >= 0)
		line = i->op.val;
	step(i);
	/* A new line's code starts with the next instruction. */
	if (i->kind != I_A)
		show_variables();
}

/* Find the state of all variables at the start of each block. */
void
debug_function(void)
{
	struct ins *i;
	struct opnd o;
	int k, n, v, again, count = 0, s;

	line = 0;
	if (nvariables == 0)
		return;
	where = zalloc(nvariables * sizeof *where);
	now = zalloc(nvariables * sizeof *now);
	shown = zalloc(nvariables * sizeof *shown);
	for (v = 0; v < nvariables; v++) {
		printf(".lvar %d %s %s%s%s\n", v, variables[v].type,
		    variables[v].name, variables[v].symbol ? " " : "",
		    variables[v].symbol ? variables[v].symbol : "");
		where[v].n = 0;
		where[v].at[0] = where[v].at[1] = -1;
		if (variables[v].symbol)
			continue;
		if (strchr("[{", variables[v].type[0]) == NULL)
			where[v].n = variables[v].type[0] == 'd' ? 4 : strchr(
			    "lLf", variables[v].type[0]) ? 2 : 1;
		if (variables[v].temp < 0)
			continue;
		n = temp_cells(variables[v].temp, &k, &s);
		if (n < 0) {			/* it has to be in memory */
			variables[v].place = k;
			variables[v].temp = -1;
			variables[v].param = 0;
			continue;
		}
		for (n = 0; n < where[v].n; n++) {
			o.kind = O_CELL;
			o.val = final_cell(n ? s : k);
			where[v].at[n] = location(&o);
		}
	}
	liveness();
	find_needed();
	for (i = code.next, k = function_line; i != &code; i = i->next) {
		count += i->kind == I_VAL;
		if (i->kind == I_LOC && i->op.val >= 0)
			k = i->op.val;
		i->line = k;
	}
	constants = zalloc((count + 1) * sizeof *constants);
	nconstants = 0;
	in = zalloc((nblocks + 1) * sizeof *in);
	in[0] = zalloc(nvariables * sizeof **in);
	for (v = 0; v < nvariables; v++)
		in[0][v] = S_UNSET;
	do {
		again = 0;
		for (k = 0; k < nblocks; k++) {
			if (in[k] == NULL)
				continue;
			memcpy(now, in[k], nvariables * sizeof *now);
			for (i = blocks[k].first; ; i = i->next) {
				step(i);
				if (i == blocks[k].last)
					break;
			}
			for (n = 0; n < blocks[k].nsucc; n++) {
				int **p = &in[blocks[k].succ[n]];

				if (*p == NULL) {
					*p = zalloc(nvariables * sizeof **p);
					again = 1;
				}
				for (v = 0; v < nvariables; v++) {
					s = join_variable(v, (*p)[v], now[v]);
					if (s != (*p)[v]) {
						(*p)[v] = s;
						again = 1;
					}
				}
			}
		}
	} while (again);
	for (v = 0; v < nvariables; v++)
		now[v] = S_UNSET;
}
