/* Give the cells registers, or places in the frame. */
#include <stdlib.h>
#include <string.h>
#include "hack.h"

int saved_regs[16];
int *places;

static unsigned long **edge;	/* which cells may not share a register */
static int *weight, *same_as, *home, *reg;
static char *crosses;		/* lives across a call */

#define HOME_NONE 1

static int
find(int c)
{
	while (same_as[c] != c)
		c = same_as[c];
	return c;
}

static void
conflict(int a, int b)
{
	if (a != b) {
		SET(edge[a], b);
		SET(edge[b], a);
	}
}

/* Estimate how often each instruction runs, from the loops it is in. */
static void
weigh(void)
{
	struct ins *i, *j, *last, *l;
	int k;

	for (i = code.next; i != &code; i = i->next)
		i->weight = 1;
	if (hack_opt == 2)
		return;
	for (l = code.next; l != &code; l = l->next) {
		if (l->kind != I_LABEL)
			continue;
		last = NULL;
		for (j = l->next; j != &code; j = j->next)
			if (j->kind == I_A && j->op.kind == O_LABEL &&
			    j->op.val == l->op.val)
				last = j;
		for (j = l; last && j != last->next; j = j->next)
			if (j->weight < 5000)
				j->weight *= 8;
	}
}

/*
 * Find stores that copy one cell to another, and parameters. The place of a
 * parameter that was moved to a temporary is free for it.
 */
static void
find_copies(void)
{
	struct ins *i;
	int from = 0, param = HOME_NONE;

	for (i = code.next; i != &code; i = i->next) {
		if (i->kind == I_A || IS_NOTE(i))
			continue;
		if (i->kind != I_C) {
			from = 0;
			param = HOME_NONE;
			continue;
		}
		if (i->dest & TO_M) {
			if (i->at && i->at->kind == O_CELL) {
				if (i->comp == C_D) {
					i->copy = from;
					if (param != HOME_NONE)
						home[i->at->val] = param;
				}
				if (i->at->val == from)
					from = 0;
			}
		}
		if (i->dest & TO_D) {
			from = 0;
			param = HOME_NONE;
			if (i->comp == C_A + C_MEM && i->at && !(i->dest &
			    TO_M)) {
				if (i->at->kind == O_CELL && i->at->val > 1)
					from = i->at->val;
				if (i->at->kind == O_FRAME && i->at->val < 0 &&
				    -i->at->val < MAX_MOVED &&
				    hack_param_moved[-i->at->val])
					param = i->at->val;
			}
		}
	}
}

static void
interference(void)
{
	unsigned long *live = zalloc(set_words * sizeof(long)), x, clobbers;
	struct ins *i;
	int k, w, c, d;

	for (k = 0; k < nblocks; k++) {
		memcpy(live, blocks[k].out, set_words * sizeof(long));
		for (i = blocks[k].last; ; i = i->prev) {
			d = -1;
			clobbers = 0;
			if (i->at && i->at->kind == O_CELL && i->kind == I_C) {
				c = i->at->val;
				if (i->dest & TO_M)
					d = c;
				if (((i->dest & TO_M) || IS_MEM(i->comp)))
					weight[c] += i->weight;
			}
			if (i->kind == I_CALL)
				clobbers = CALL_CLOBBERS;
			if (i->kind == I_HELP)
				clobbers = HELPER_CLOBBERS;
			for (w = 0; w < set_words; w++)
				for (x = live[w]; x; x &= x - 1) {
					c = w * 64 + __builtin_ctzl(x);
					if (c == D_CELL)
						continue;
					if (d >= 0 && c != i->copy)
						conflict(c, d);
					if (i->kind == I_CALL && c > 15)
						crosses[c] = 1;
					for (int r = 2; clobbers >> r; r++)
						if (clobbers >> r & 1)
							conflict(c, r);
				}
			step_back(i, live);
			if (i == blocks[k].first)
				break;
		}
	}
	/* Everything that lives from the start has a value then. */
}

static void
coalesce(void)
{
	struct ins *i;
	int a, b, w, k;

	for (i = code.next; i != &code; i = i->next) {
		if (i->kind != I_C || i->copy == 0)
			continue;
		a = find(i->copy);
		b = find(i->at->val);
		if (a == b || (a < 16 && b < 16) || HAS(edge[a], b))
			continue;
		if (b < 16) {
			k = a;
			a = b;
			b = k;
		}
		/* now b goes into a */
		if (a >= 16 && crosses[a] != crosses[b])
			continue;
		if (a < 16 && home[b] != HOME_NONE)
			continue;
		if (home[a] != HOME_NONE && home[b] != HOME_NONE)
			continue;
		same_as[b] = a;
		weight[a] += weight[b] - 2 * i->weight;
		if (home[b] != HOME_NONE)
			home[a] = home[b];
		for (k = 0; k < ncells; k++)
			if (HAS(edge[b], k)) {
				SET(edge[a], k);
				SET(edge[k], a);
			}
	}
}

static int
by_weight(const void *a, const void *b)
{
	int x = *(const int *)a, y = *(const int *)b;

	return weight[x] != weight[y] ? weight[y] - weight[x] : x - y;
}

/* What cell c became. */
int
final_cell(int c)
{
	c = find(c);
	return reg[c] >= 0 ? reg[c] : c;
}

void
allocate(void)
{
	static const char order[] = { 5, 6, 7, 8, 13, 9, 4, 3, 2 };
	static const char kept[] = { 10, 11, 12, 14, 15 };
	int *list, n = 0, c, k, r, used, spilled = 0;
	struct ins *i;

	for (k = 0; k < 16; k++)
		saved_regs[k] = -1;
	liveness();
	check_stored();
	edge = zalloc(ncells * sizeof *edge);
	weight = zalloc(ncells * sizeof *weight);
	same_as = zalloc(ncells * sizeof *same_as);
	home = zalloc(ncells * sizeof *home);
	reg = zalloc(ncells * sizeof *reg);
	crosses = zalloc(ncells);
	places = zalloc(ncells * sizeof *places);
	list = zalloc(ncells * sizeof *list);
	for (c = 0; c < ncells; c++) {
		edge[c] = zalloc(set_words * sizeof(long));
		same_as[c] = c;
		home[c] = HOME_NONE;
		reg[c] = c < 16 ? c : -1;
	}
	weigh();
	find_copies();
	interference();
	if (hack_opt)
		coalesce();
	for (c = 16; c < ncells; c++)
		if (same_as[c] == c && weight[c])
			list[n++] = c;
	qsort(list, n, sizeof *list, by_weight);
	for (k = 0; k < n; k++) {
		c = list[k];
		used = 0;
		for (r = 0; r < ncells; r++)
			if (HAS(edge[c], r) && reg[find(r)] >= 0)
				used |= 1 << reg[find(r)];
		/* A parameter that is used little stays where it is. */
		if (home[c] != HOME_NONE && weight[c] < 4)
			continue;
		if (!crosses[c])
			for (r = 0; r < (int)sizeof order; r++)
				if (!(used >> order[r] & 1)) {
					reg[c] = order[r];
					break;
				}
		if (reg[c] >= 0 || hack_opt == 0)
			continue;
		for (r = 0; r < (int)sizeof kept; r++)
			if (!(used >> kept[r] & 1) &&
			    (saved_regs[(int)kept[r]] >= 0 || weight[c] > 9 +
			    2 * (home[c] != HOME_NONE))) {
				reg[c] = kept[r];
				saved_regs[(int)kept[r]] = 0;
				break;
			}
	}
	for (r = 0; r < 16; r++)
		if (saved_regs[r] >= 0)
			saved_regs[r] = frame_size++;
	/* The words used most go near the top of the stack. */
	for (k = 0; k < n; k++)
		if (reg[c = list[k]] < 0 && home[c] == HOME_NONE)
			spilled++;
	for (k = 0; k < n; k++)
		if (reg[c = list[k]] < 0)
			places[c] = home[c] != HOME_NONE ? home[c] :
			    frame_size + --spilled;
	for (k = 0; k < n; k++)
		if (reg[list[k]] < 0 && home[list[k]] == HOME_NONE)
			spilled++;
	frame_size += spilled;
	for (i = code.next; i != &code; i = i->next)
		if ((i->kind == I_A || i->kind == I_VAL) &&
		    i->op.kind == O_CELL) {
			i->op.val = final_cell(i->op.val);
			/* Loading a parameter that stays: no copy */
		} else if (i->kind == I_A && i->op.kind == O_FRAME &&
		    i->op.val < 0)
			for (k = 0; k < n; k++)
				if (home[list[k]] == i->op.val &&
				    reg[list[k]] < 0) {
					i->op.kind = O_CELL;
					i->op.val = list[k];
					break;
				}
}
