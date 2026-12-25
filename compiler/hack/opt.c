/* Improve a list of Hack instructions. */
#include <stdlib.h>
#include <string.h>
#include "hack.h"

const char *comp_name[] = { "0", "1", "-1", "D", "A", "!D", "!A", "-D", "-A",
	"D+1", "A+1", "D-1", "A-1", "D+A", "D-A", "A-D", "D&A", "D|A" };
const char comp_uses[] = { 0, 0, 0, TO_D, TO_A, TO_D, TO_A, TO_D, TO_A, TO_D,
	TO_A, TO_D, TO_A, TO_A|TO_D, TO_A|TO_D, TO_A|TO_D, TO_A|TO_D,
	TO_A|TO_D };

struct block *blocks;
int nblocks, set_words;

struct ins *
following(struct ins *i)
{
	do
		i = i->next;
	while (IS_NOTE(i) && i != &code);
	return i;
}

static struct ins *
before(struct ins *i)
{
	do
		i = i->prev;
	while (IS_NOTE(i) && i != &code);
	return i;
}

int
same_op(struct opnd *a, struct opnd *b)
{
	return a->kind == b->kind && a->val == b->val &&
	    (a->kind != O_SYM || strcmp(a->sym, b->sym) == 0);
}

static int uses(struct ins *i) { return comp_uses[BASE(i->comp)]; }

/* A jump: the I_C after the I_A with the label */
static int
is_jump(struct ins *i)
{
	return i->kind == I_C && i->jump;
}

static int
ends_block(struct ins *i)
{
	return is_jump(i) || i->kind == I_TABLE || i->kind == I_RET;
}

/* A store in i is about to go, as it is not needed or (`at`) done already. */
static void
not_stored(struct ins *i, struct opnd *at)
{
	struct ins *n;

	if (i->var == 0)
		return;
	n = add_after(i, I_VAL);
	n->var = i->var;
	n->what = at ? V_STORED : V_LOST;
	if (at)
		n->op = *at;
	i->var = 0;
}

/* Note in each instruction what A is before it. */
void
find_operands(void)
{
	struct ins *i;
	struct opnd *a = NULL;

	for (i = code.next; i != &code; i = i->next) {
		i->at = a;
		switch (i->kind) {
		case I_A: a = &i->op; break;
		case I_C:
			if ((i->dest & TO_A) || i->jump == JMP)
				a = NULL;
			break;
		case I_LOC:
		case I_VAL: break;
		default: a = NULL;
		}
	}
}

/*
 * Follow the values of A and D from the start of a block, and remove what
 * computes them again.
 */
#define NFACTS 8

static int
forward_values(void)
{
	struct opnd *a = NULL, *fact[NFACTS], *d_val = NULL, zero[3], *w;
	int n = 0, k, m, done = 0, mem, has;
	struct ins *i, *p;

	for (k = 0; k < 3; k++) {
		zero[k].kind = O_CONST;
		zero[k].val = k - 1;
		zero[k].sym = NULL;
	}
	for (i = code.next; i != &code; i = i->next) {
		switch (i->kind) {
		case I_LOC:
		case I_VAL:
			continue;
		case I_A:
			/* not that of a jump: target() looks for it */
			if (a && same_op(a, &i->op) &&
			    i->op.kind != O_LABEL) {
				i = del(i);
				done = 1;
			} else
				a = &i->op;
			continue;
		case I_PUSH:
			a = NULL;
			continue;
		case I_POP:
			a = NULL;
			continue;
		case I_C:
			break;
		default:
			a = d_val = NULL;
			n = 0;
			continue;
		}
		has = 0;
		for (k = 0; a && k < n; k++)
			has |= same_op(fact[k], a);
		mem = IS_MEM(i->comp);
		if (i->comp == C_A + C_MEM && has && !i->vol) {
			i->comp = C_D;
			done = 1;
		}
		if (i->comp == C_A && a && d_val && same_op(a, d_val)) {
			i->comp = C_D;
			done = 1;
		}
		if (i->comp == C_D && !i->jump) {
			if (i->dest & TO_D) {
				i->dest &= ~TO_D;
				done = 1;
			}
			if ((i->dest & TO_M) && has && !i->vol) {
				not_stored(i, a);
				i->dest &= ~TO_M;
				done = 1;
			}
			if (i->dest == 0) {
				i = del(i);
				continue;
			}
			if (d_val && d_val->kind == O_CONST &&
			    abs(d_val->val) <= 1) {
				i->comp = d_val->val == 0 ? C_0 :
				    d_val->val == 1 ? C_1 : C_M1;
				done = 1;
			}
		}
		if (i->dest & TO_M) {
			for (k = m = 0; k < n; k++) {
				w = fact[k];
				if (a == NULL ? w->kind != O_CELL :
				    a->kind == O_CONST ? w->kind != O_CONST &&
				    w->kind != O_SYM : !same_op(w, a) &&
				    !(w->kind == O_CONST && a->kind != O_CELL))
					fact[m++] = w;
				else if (a == NULL && w->kind == O_CELL)
					fact[m++] = w;
			}
			if (a == NULL)		/* through a pointer */
				for (k = n = 0; k < m; k++)
					if (fact[k]->kind == O_CELL)
						fact[n++] = fact[k];
			if (a != NULL)
				n = m;
		}
		if (i->dest & TO_D) {
			n = 0;
			d_val = NULL;
			if (i->comp == C_A)
				d_val = a;
			else if (i->comp <= C_M1)
				d_val = &zero[i->comp == C_0 ? 1 :
				    i->comp == C_1 ? 2 : 0];
			else if (i->comp == C_A + C_MEM && a && !i->vol &&
			    !(i->dest & TO_M))
				fact[n++] = a;
		}
		if ((i->dest & TO_M) && a && !i->vol && n < NFACTS &&
		    (i->comp == C_D || (i->dest & TO_D) || (d_val &&
		    d_val->kind == O_CONST && i->comp <= C_M1 && d_val->val ==
		    (i->comp == C_0 ? 0 : i->comp == C_1 ? 1 : -1))))
			fact[n++] = a;
		if ((i->dest & TO_A) || i->jump == JMP)
			a = NULL;
	}
	return done;
}

/* Control flow */

static struct ins **label_at;
static int *label_uses, nlabels;

static void
find_labels(void)
{
	struct ins *i;
	int k;

	nlabels = new_label() + 1;
	label_at = zalloc(nlabels * sizeof *label_at);
	label_uses = zalloc(nlabels * sizeof *label_uses);
	for (i = code.next; i != &code; i = i->next) {
		if (i->kind == I_LABEL)
			label_at[i->op.val] = i;
		else if (i->kind == I_A && i->op.kind == O_LABEL)
			label_uses[i->op.val]++;
		else if (i->kind == I_TABLE)
			for (k = 0; k < i->n; k++)
				label_uses[i->table[k]]++;
	}
}

static struct ins *
target(struct ins *jump)
{
	return label_at[before(jump)->op.val];
}

/* Say after p that nothing is known about a variable. */
static void
forget(struct ins *p, int var)
{
	struct ins *i;

	for (i = p->next; i->kind == I_VAL && i->what == V_KILL; i = i->next)
		if (i->var == var)
			return;
	i = add_after(p, I_VAL);
	i->var = var;
	i->what = V_KILL;
}

/* The notes from i to `end` are no longer passed on one way to p. */
static void
forget_all(struct ins *i, struct ins *end, struct ins *p)
{
	for (; i != end && i != &code; i = i->next)
		if (i->kind == I_VAL)
			forget(p, i->var);
}

/* The notes from i to `end` are now passed on one more way. */
static void
kill_notes(struct ins *i, struct ins *end)
{
	for (; i != end && i != &code; i = i->next)
		if (i->kind == I_VAL)
			i->what = V_KILL;
}

static int
final_target(int l)
{
	struct ins *i;
	int n;

	for (n = 0; n < 20; n++) {
		i = label_at[l];
		while (i->kind == I_LABEL)
			i = following(i);
		if (i->kind != I_A || i->op.kind != O_LABEL ||
		    following(i)->jump != JMP || i->op.val == l)
			break;
		forget_all(label_at[l], following(i), label_at[i->op.val]);
		l = i->op.val;
	}
	return l;
}

/* Is there only labels between i and its target? */
static int
goes_to_next(struct ins *i)
{
	struct ins *t = target(i);

	do
		i = following(i);
	while (i->kind == I_LABEL && i != t);
	return i == t;
}

static struct ins *
insert_label(struct ins *p)
{
	struct ins *i = add_after(p, I_LABEL);

	i->op.val = new_label();
	return i;
}

/*
 * Remove what cannot be reached. All of it: if a part stayed, its pushes and
 * pops might not balance, and emit.c would count a wrong depth of the stack.
 */
static int
unreachable(void)
{
	struct ins *i, **todo = zalloc((new_label() + 2) * sizeof *todo);
	int k, n = 0, done = 0;

	for (i = code.next; i != &code; i = i->next)
		i->reached = 0;
#define REACH(l) (label_at[l]->reached ? 0 : \
	(label_at[l]->reached = 1, todo[n++] = label_at[l], 0))
	for (i = code.next; ; i = todo[--n]->next) {
		for (; i != &code; i = i->next) {
			if (i->kind == I_LABEL && i->reached)
				break;
			i->reached = 1;
			if (is_jump(i))
				REACH(before(i)->op.val);
			for (k = 0; i->kind == I_TABLE && k < i->n; k++)
				REACH(i->table[k]);
			if (i->kind == I_TABLE || i->kind == I_RET ||
			    (is_jump(i) && i->jump == JMP))
				break;
		}
		if (n == 0)
			break;
	}
#undef REACH
	for (i = code.next; i != &code; i = i->next) {
		if (i->reached || (i->kind == I_LOC &&
		    following(i)->kind == I_LABEL && following(i)->reached))
			continue;
		done |= !IS_NOTE(i);
		i = del(i);
	}
	return done;
}

static int
flow(void)
{
	struct ins *i, *p, *q, *t;
	int k, done;

	find_labels();
	done = unreachable();
	find_labels();
	for (i = code.next; i != &code; i = i->next) {
		if (i->kind == I_TABLE)
			for (k = 0; k < i->n; k++)
				i->table[k] = final_target(i->table[k]);
		if (i->kind == I_A && i->op.kind == O_LABEL &&
		    (k = final_target(i->op.val)) != i->op.val) {
			i->op.val = k;
			done = 1;
		}
	}
	find_labels();
	for (i = code.next; i != &code; i = i->next) {
		if (i->kind == I_LABEL && label_uses[i->op.val] == 0) {
			i = del(i);
			continue;
		}
		if ((is_jump(i) && i->jump == JMP) || i->kind == I_TABLE ||
		    i->kind == I_RET) {
			for (p = i->next; p != &code && p->kind != I_LABEL;
			    p = p->next) {
				if (p->kind == I_LOC && following(p)->kind ==
				    I_LABEL)
					continue;
				done |= p->kind != I_VAL;
				p = del(p);
			}
		}
		if (!is_jump(i))
			continue;
		if (goes_to_next(i)) {
			kill_notes(i, target(i));
			p = before(i);
			del(i);
			i = del(p);
			done = 1;
			continue;
		}
		/* A jump around a jump */
		p = following(i);
		q = following(p);
		if (i->jump != JMP && p->kind == I_A && is_jump(q) &&
		    q->jump == JMP) {
			for (t = following(q); t->kind == I_LABEL; t =
			    following(t))
				if (t == target(i)) {
					forget_all(i, q, label_at[p->op.val]);
					kill_notes(i, t);
					before(i)->op.val = p->op.val;
					i->jump = 7 - i->jump;
					del(p);
					del(q);
					done = 1;
					break;
				}
		}
	}
	return done;
}

static int
same_ins(struct ins *p, struct ins *q)
{
	if (p->kind != q->kind)
		return 0;
	switch (p->kind) {
	case I_A:
		return same_op(&p->op, &q->op);
	case I_C:
		return p->comp == q->comp && p->dest == q->dest &&
		    p->jump == q->jump;
	case I_PUSH:
		return p->comp == q->comp;
	case I_POP:
		return p->op.val == q->op.val;
	case I_CALL:
	case I_HELP:
		return same_op(&p->op, &q->op);
	}
	return 0;
}

/*
 * The instructions from l to q are now also used instead of those from s to i.
 * What the notes say has to hold for both.
 */
static void
merge_notes(struct ins *s, struct ins *i, struct ins *l, struct ins *q,
    struct ins *start)
{
	struct ins *a = s, *b = l, *p;

	for (;;) {
		while (a != i && !(a->kind == I_VAL || a->var))
			a = a->next;
		while (b != q && !(b->kind == I_VAL || b->var))
			b = b->next;
		if (a == i || b == q)
			break;
		if (a->kind != b->kind || a->var != b->var ||
		    a->what != b->what || a->n != b->n ||
		    a->value[0] != b->value[0] || a->value[1] != b->value[1])
			break;
		a = a->next;
		b = b->next;
	}
	if (a == i && b == q)
		return;
	for (p = s; p != i; p = p->next)
		if (p->var)
			forget(start, p->var);
	for (p = l; p != q; p = p->next)
		if (p->var) {
			forget(start, p->var);
			if (p->kind == I_VAL)
				p->what = V_KILL;
			else
				p->var = 0;
		}
}

/* Let a jump go to instructions before its target that equal those before it. */
static int
merge_tails(void)
{
	struct ins *i, *p, *q, *r, *s, *l;
	int n, m, k, sp, done = 0;

	find_labels();
	for (i = code.next; i != &code; i = i->next) {
		if (!is_jump(i) || i->jump != JMP)
			continue;
		p = before(i);
		/* the places that go on where this goes on */
		for (q = code.next; q != &code; q = q->next) {
			if (q == target(i))
				r = q;
			else if (is_jump(q) && q->jump == JMP && q != i &&
			    before(q)->op.val == p->op.val)
				r = before(q);
			else
				continue;
			if (label_at[p->op.val] == NULL)
				continue;
			r = before(r);
			while (r->kind == I_LABEL && q->kind == I_LABEL)
				r = before(r);
			if (r == &code || r == i || ends_block(r))
				continue;
			s = before(p);
			l = NULL;
			/* A is known only from its load on. And what is pushed
			 * must be popped: emit.c takes the depth of the stack
			 * after the jump from the instructions before it. */
			for (n = m = sp = 0; s != &code && r != &code &&
			    s != r && r != before(p) && same_ins(s, r) &&
			    !ends_block(s); ) {
				m++;
				if (r->kind == I_PUSH)
					sp++;
				if (r->kind == I_POP)
					sp -= r->op.val;
				if (sp == 0 && r->kind == I_A) {
					l = r;
					n = m;
				}
				s = before(s);
				r = before(r);
			}
			if (l == NULL || n < 2 || l == q)
				continue;
			for (s = p, k = 0; k < n; k++)
				s = before(s);
			r = l;
			l = insert_label(l->prev);
			merge_notes(s, i, r, q, l);
			while (n--)
				del(before(p));
			p->op.val = l->op.val;
			find_labels();
			done = 1;
			break;
		}
	}
	return done;
}

/*
 * Repeat a short test from the top of a loop at its end, instead of a jump to
 * the top.
 */
static int
rotate(void)
{
	struct ins *i, *p, *q, *t, *c;
	int n, after, done = 0;

	find_labels();
	for (i = code.next; i != &code; i = i->next) {
		if (!is_jump(i) || i->jump != JMP)
			continue;
		p = before(i);
		t = target(i);
		for (q = t->prev; q != &code && q != i; q = q->prev)
			;
		if (q == i)
			continue;		/* it goes forward */
		n = 0;
		for (q = following(t); q->kind == I_A || q->kind == I_C ||
		    q->kind == I_LABEL; q = following(q)) {
			if (q->kind == I_LABEL)
				continue;
			n++;
			if (is_jump(q))
				break;
		}
		if (!is_jump(q) || q->jump == JMP || n > 14 || q == i)
			continue;
		after = insert_label(q)->op.val;
		c = i;
		for (q = t->next; ; q = q->next) {
			if (q->kind == I_LABEL)
				continue;
			c = add_after(c, q->kind);
			c->var = q->var;
			c->what = q->what;
			c->n = q->n;
			c->value[0] = q->value[0];
			c->value[1] = q->value[1];
			c->first = q->first;
			c->op = q->op;
			c->comp = q->comp;
			c->dest = q->dest;
			c->vol = q->vol;
			c->jump = q->jump;
			if (is_jump(q))
				break;
		}
		n = before(c)->op.val;
		before(c)->op.val = after;
		c->jump = 7 - c->jump;
		c = add_after(c, I_A);
		c->op.kind = O_LABEL;
		c->op.val = n;
		c = add_after(c, I_C);
		c->jump = JMP;
		del(p);
		del(i);
		i = c;
		find_labels();
		done = 1;
	}
	return done;
}

/* Liveness */

static void
use_cell(unsigned long *live, struct ins *i)
{
	if (i->at && i->at->kind == O_CELL)
		SET(live, i->at->val);
}

void
step_back(struct ins *i, unsigned long *live)
{
	switch (i->kind) {
	case I_C:
		if (i->dest & TO_D)
			CLR(live, D_CELL);
		if ((i->dest & TO_M) && i->at && i->at->kind == O_CELL)
			CLR(live, i->at->val);
		if (uses(i) & TO_D)
			SET(live, D_CELL);
		if (IS_MEM(i->comp))
			use_cell(live, i);
		break;
	case I_CALL:
		live[0] &= ~(unsigned long)(CALL_CLOBBERS | 1 << D_CELL);
		live[0] |= i->uses;
		break;
	case I_HELP:
		live[0] &= ~(unsigned long)(HELPER_CLOBBERS | 1 << D_CELL);
		live[0] |= i->uses;
		break;
	case I_PUSH:
		if (i->comp == C_D)
			SET(live, D_CELL);
		break;
	case I_TABLE:
		SET(live, D_CELL);
		break;
	case I_RET:
		live[0] = i->uses;
		break;
	}
}

void
liveness(void)
{
	struct ins *i;
	int n, k, w, again, *block_of;
	unsigned long *live, x;
	struct block *b;

	find_operands();
	find_labels();
	block_of = zalloc(nlabels * sizeof *block_of);
	n = 1;
	for (i = code.next; i != &code; i = i->next)
		if (i->kind == I_LABEL || ends_block(i))
			n++;
	blocks = zalloc((n + 1) * sizeof *blocks);
	set_words = (ncells + 63) / 64;
	nblocks = 0;
	for (i = code.next; i != &code; ) {
		b = &blocks[nblocks];
		b->first = i;
		while (i->kind == I_LABEL || IS_NOTE(i)) {
			if (i->kind == I_LABEL)
				block_of[i->op.val] = nblocks;
			if (i->next == &code)
				break;
			i = i->next;
		}
		while (!ends_block(i) && i->next != &code &&
		    i->next->kind != I_LABEL)
			i = i->next;
		b->last = i;
		i = i->next;
		nblocks++;
	}
	for (k = 0; k < nblocks; k++) {
		b = &blocks[k];
		b->in = zalloc(set_words * sizeof(long));
		b->out = zalloc(set_words * sizeof(long));
		i = b->last;
		if (i->kind == I_TABLE) {
			b->succ = zalloc(i->n * sizeof(int));
			for (w = 0; w < i->n; w++)
				b->succ[b->nsucc++] = block_of[i->table[w]];
			continue;
		}
		b->succ = zalloc(2 * sizeof(int));
		if (is_jump(i))
			b->succ[b->nsucc++] = block_of[before(i)->op.val];
		if (!(is_jump(i) && i->jump == JMP) && i->kind != I_RET &&
		    k + 1 < nblocks)
			b->succ[b->nsucc++] = k + 1;
	}
	live = zalloc(set_words * sizeof(long));
	do {
		again = 0;
		for (k = nblocks - 1; k >= 0; k--) {
			b = &blocks[k];
			for (n = 0; n < b->nsucc; n++)
				for (w = 0; w < set_words; w++)
					b->out[w] |= blocks[b->succ[n]].in[w];
			memcpy(live, b->out, set_words * sizeof(long));
			for (i = b->last; ; i = i->prev) {
				step_back(i, live);
				if (i == b->first)
					break;
			}
			if (memcmp(live, b->in, set_words * sizeof(long))) {
				memcpy(b->in, live, set_words * sizeof(long));
				again = 1;
			}
		}
	} while (again);
}

/* Remove what computes something that is not needed. */
static int
dead(void)
{
	unsigned long *live;
	struct ins *i, *prev;
	int k, a_live, done = 0, drop, first;

	liveness();
	live = zalloc(set_words * sizeof(long));
	for (k = 0; k < nblocks; k++) {
		memcpy(live, blocks[k].out, set_words * sizeof(long));
		a_live = 0;
		for (i = blocks[k].last, first = 0; !first; i = prev) {
			prev = i->prev;
			first = i == blocks[k].first;
			i->live_d = HAS(live, D_CELL);
			if (i->kind == I_A) {
				if (!a_live) {
					del(i);
					done = 1;
				}
				a_live = 0;
				continue;
			}
			if (IS_NOTE(i))
				continue;
			if (i->kind != I_C) {
				a_live = 0;
				step_back(i, live);
				continue;
			}
			drop = 0;
			if ((i->dest & TO_D) && !i->live_d)
				drop |= TO_D;
			if ((i->dest & TO_A) && !a_live)
				drop |= TO_A;
			if ((i->dest & TO_M) && i->at && i->at->kind == O_CELL
			    && i->at->val > D_CELL && !HAS(live, i->at->val))
				drop |= TO_M;
			if (drop && !(i->vol && IS_MEM(i->comp) &&
			    drop == i->dest)) {
				if (drop & TO_M)
					not_stored(i, NULL);
				i->dest &= ~drop;
				done = 1;
				if (i->dest == 0 && !i->jump) {
					del(i);
					continue;
				}
			}
			step_back(i, live);
			if (i->dest & TO_A)
				a_live = 0;
			if ((uses(i) & TO_A) || (i->dest & TO_M) || i->jump)
				a_live = 1;
		}
	}
	return done;
}

void set_live_d(void) { dead(); }

/* Join neighbouring instructions. */
static int
join(void)
{
	static const char to_operand[] = { [C_NOTD] = C_NOTA, [C_NEGD] =
	    C_NEGA, [C_DINC] = C_AINC, [C_DDEC] = C_ADEC, [C_D] = C_A };
	struct ins *i, *j, *k;
	int done = 0;

	for (i = code.next; i != &code; i = i->next) {
		if (i->kind != I_C || i->jump)
			continue;
		j = following(i);
		if (j->kind == I_C && !j->jump) {
			/* D = x; A = D */
			if ((i->dest & TO_D) && j->comp == C_D &&
			    j->dest == TO_A) {
				i->dest |= TO_A;
				i->live_d = j->live_d;
				del(j);
				done = 1;
				continue;
			}
			/* D = x; M = D */
			if ((i->dest & TO_D) && !(i->dest & (TO_A|TO_M)) &&
			    j->comp == C_D && j->dest == TO_M &&
			    !i->vol && !(IS_MEM(i->comp) && j->vol)) {
				i->dest |= TO_M;
				i->var = j->var;
				i->vol = j->vol;
				i->live_d = j->live_d;
				del(j);
				done = 1;
				continue;
			}
			/* A = x; D = A */
			if (i->dest == TO_A && j->comp == C_A &&
			    j->dest == TO_D) {
				i->dest |= TO_D;
				i->live_d = j->live_d;
				del(j);
				done = 1;
				continue;
			}
			/* M = x; D = M */
			if ((i->dest & TO_M) && !(i->dest & TO_A) &&
			    j->comp == C_A + C_MEM && !i->vol && !j->vol &&
			    !(j->dest & TO_M)) {
				i->dest |= j->dest;
				i->live_d = j->live_d;
				del(j);
				done = 1;
				continue;
			}
			/* D = M; D = D + 1 */
			if (i->dest == TO_D && BASE(i->comp) == C_A &&
			    j->comp < C_MEM && j->comp != C_D &&
			    j->comp < (int)sizeof to_operand &&
			    to_operand[j->comp] && !(j->dest & TO_M) &&
			    ((j->dest & TO_D) || !j->live_d)) {
				i->comp = to_operand[j->comp] + (IS_MEM(i->comp)
				    ? C_MEM : 0);
				i->dest = j->dest;
				i->live_d = j->live_d;
				del(j);
				done = 1;
				continue;
			}
		}
		/* D = D + 1; @x; M = D */
		if (i->dest == TO_D && !(uses(i) & TO_A) && j->kind == I_A) {
			k = following(j);
			if (k->kind == I_C && k->comp == C_D && !k->jump &&
			    k->dest == TO_M) {
				k->comp = i->comp;
				if (k->live_d)
					k->dest |= TO_D;
				i = del(i);
				done = 1;
				continue;
			}
			/* D = -D; @x; D = D + M */
			if (i->comp == C_NEGD && k->kind == I_C && !k->jump &&
			    BASE(k->comp) == C_DADDA && ((k->dest & TO_D) ||
			    !k->live_d)) {
				k->comp += C_ASUBD - C_DADDA;
				i = del(i);
				done = 1;
			}
		}
	}
	return done;
}

/* Push the next argument in the place of the previous one. */
static void
join_pops(void)
{
	struct ins *i, *j;

	for (i = code.next; i != &code; i = i->next) {
		if (i->kind != I_POP || i->op.val <= 0)
			continue;
		for (j = i->next; j != &code; j = j->next) {
			if (j->kind == I_PUSH) {
				if (--i->op.val == 0)
					i = del(i);
				j->op.val = 1;
				break;
			}
			if (j->kind == I_RET) {
				i = del(i);
				break;
			}
			if (j->kind == I_LABEL || j->kind == I_CALL ||
			    j->kind == I_POP || ends_block(j) ||
			    (j->kind == I_A && j->op.kind == O_CELL &&
			    j->op.val == 0))
				break;
		}
	}
}

void
optimize(int allocated)
{
	int n, again;

	if (hack_opt == 0) {
		flow();
		return;
	}
	for (n = 0; n < 30; n++) {
		again = flow();
		again |= forward_values();
		again |= dead();
		again |= join();
		if (!again)
			break;
	}
	if (!allocated) {
		if (hack_opt == 1 && rotate())
			optimize(0);
		return;
	}
	if (allocated == 1 && merge_tails()) {
		while (merge_tails())
			;
		optimize(2);
	}
	if (allocated == 1)
		join_pops();
}
