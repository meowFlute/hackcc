/* Instruction selection: from the trees of the front end to `code`. */
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "hack.h"
#include "debug.h"

int hack_opt = 1, hack_debug;
struct ins code;
int ncells, frame_size;
static int first_label, labels;

static struct interpass **stmts;
static int nstmts, maxstmts;

/* Temporaries of the front end. */
struct temp {
	int cell[2];		/* its words */
	int place;		/* or its place in the frame, if >= 0 */
	char nonneg;		/* never negative as an int */
	int defs, uses;
	char set;		/* an assignment was compiled */
};
static struct temp *temps;
static int temp_base, ntemps;

#define ISWORD(t)	((t) < LONG || (t) > BTMASK)
#define ISLONG(t)	((t) == LONG || (t) == ULONG)
#define ISDOUBLE(t)	((t) == DOUBLE || (t) == LDOUBLE)
#define ISQUAD(t)	((t) == LONGLONG || (t) == ULONGLONG)
#define INMEMORY(t)	(ISDOUBLE(t) || ISQUAD(t))	/* of four words */
#define ISFLT(t)	((t) == FLOAT || ISDOUBLE(t))
#define ISCONST(p)	((p)->n_op == ICON && (p)->n_name[0] == 0)
#define VALUE(p)	((int)(short)getlval(p))
#define HARD		1000

void e2print(NODE *, int, int *, int *);

/* Memory for one function */

static struct chunk { struct chunk *next; } *chunks;

void *
zalloc(size_t n)
{
	struct chunk *c = calloc(1, sizeof *c + 8 + n);

	c->next = chunks;
	chunks = c;
	return (char *)c + 16;
}

static void
free_all(void)
{
	struct chunk *c;

	while ((c = chunks) != NULL) {
		chunks = c->next;
		free(c);
	}
}

/* Instructions */

struct ins *
add_after(struct ins *p, int kind)
{
	struct ins *i = zalloc(sizeof *i);

	i->kind = kind;
	i->prev = p;
	i->next = p->next;
	p->next->prev = i;
	p->next = i;
	return i;
}

struct ins *
del(struct ins *i)
{
	i->prev->next = i->next;
	i->next->prev = i->prev;
	return i->prev;
}

static struct ins *add(int kind) { return add_after(code.prev, kind); }

static struct ins *
load(int kind, int val, char *sym)
{
	struct ins *i = add(I_A);

	i->op.kind = kind;
	i->op.val = val;
	i->op.sym = sym;
	return i;
}

static struct ins *
op(int dest, int comp)
{
	struct ins *i = add(I_C);

	i->dest = dest;
	i->comp = comp;
	return i;
}

static void
jump(int cond, int label)
{
	load(O_LABEL, label, NULL);
	op(0, cond == JMP ? C_0 : C_D)->jump = cond;
}

static void label(int l) { add(I_LABEL)->op.val = l; }
int new_label(void) { return labels++; }
int new_cell(void) { return ncells++; }
static void store(int cell) { load(O_CELL, cell, NULL); op(TO_M, C_D); }

static void
push(int comp)
{
	add(I_PUSH)->comp = comp;
}

static void
pop(int n)
{
	if (n)
		add(I_POP)->op.val = n;
}

static void
help(char *name, unsigned uses)
{
	struct ins *i = add(I_HELP);

	i->op.kind = O_SYM;
	i->op.sym = name;
	i->uses = uses;
	i->back = new_label();
}

/* Trees */

static NODE *
node(int o, TWORD t, NODE *l, NODE *r)
{
	NODE *p = zalloc(sizeof *p);

	p->n_op = o;
	p->n_type = t;
	p->n_name = "";
	p->n_left = l;
	p->n_right = r;
	return p;
}

static NODE *
con(int v)
{
	NODE *p = node(ICON, INT, NULL, NULL);

	setlval(p, (short)v);
	return p;
}

/* A leaf for a cell. The front end does not make nodes of this kind. */
#define CELL CCODES

static NODE *
cell(int c)
{
	NODE *p = node(CELL, INT, NULL, NULL);

	p->n_rval = c;
	return p;
}

/* The address of a place in the frame */
static NODE *
place(int pos)
{
	NODE *p = node(OREG, PTR|INT, NULL, NULL);

	setlval(p, pos);
	return p;
}

static NODE *
copy(NODE *p)
{
	NODE *q = zalloc(sizeof *q);

	*q = *p;
	if (optype(p->n_op) != LTYPE)
		q->n_left = copy(p->n_left);
	if (optype(p->n_op) == BITYPE)
		q->n_right = copy(p->n_right);
	return q;
}

static int
same(NODE *p, NODE *q)
{
	if (p->n_op != q->n_op)
		return 0;
	switch (optype(p->n_op)) {
	case LTYPE:
		if (p->n_op == TEMP || p->n_op == CELL)
			return p->n_rval == q->n_rval;
		return getlval(p) == getlval(q) &&
		    strcmp(p->n_name, q->n_name) == 0;
	case UTYPE:
		if ((dope[p->n_op] & CALLFLG))
			return 0;
		return same(p->n_left, q->n_left);
	}
	if (p->n_op == ASSIGN || p->n_op == STASG || (dope[p->n_op] & CALLFLG))
		return 0;
	return same(p->n_left, q->n_left) && same(p->n_right, q->n_right);
}

static struct temp *
temp(NODE *p)
{
	return &temps[p->n_rval - temp_base];
}

/* The cells of a temporary; -1: it is in the frame, at *lo. */
int
temp_cells(int n, int *lo, int *hi)
{
	struct temp *t = &temps[n - temp_base];

	*lo = t->cell[0];
	*hi = t->cell[1];
	if (t->place < 0)
		return 0;
	*lo = t->place;
	return -1;
}

static int
words(TWORD t)
{
	return INMEMORY(t) ? 4 : ISLONG(t) || t == FLOAT ? 2 : 1;
}

static NODE *
plus(NODE *p, int n)
{
	if (n == 0)
		return p;
	if (p->n_op == ICON || p->n_op == OREG) {
		p = copy(p);
		setlval(p, getlval(p) + n);
		return p;
	}
	if (p->n_op == PLUS && ISCONST(p->n_right))
		return plus(p->n_left, n + VALUE(p->n_right));
	return node(PLUS, p->n_type, p, con(n));
}

/* The memory word at an address */
static NODE *
mem(NODE *p, int vol)
{
	NODE *q;

	if (p->n_op == ICON) {
		q = copy(p);
		q->n_op = NAME;
	} else
		q = node(UMUL, INT, p, NULL);
	q->n_type = INT;
	q->n_qual = vol;
	return q;
}

/*
 * Rewrite a tree to have fewer forms: no conversions between types of one
 * word, constants on the right, addresses in the frame as OREG. A node has the
 * type that decides how it works, its operands may have others.
 */
static NODE *
tidy(NODE *p)
{
	int o = p->n_op, l;
	NODE *q;

	if (optype(o) != LTYPE)
		p->n_left = tidy(p->n_left);
	if (optype(o) == BITYPE)
		p->n_right = tidy(p->n_right);
	switch (o) {
	case REG:
		p->n_op = OREG;
		setlval(p, 0);
		return p;
	case ICON:
		if (ISWORD(p->n_type) && ISCONST(p))
			setlval(p, VALUE(p));
		return p;
	case SCONV:
	case PCONV:
		q = p->n_left;
		if (ISWORD(p->n_type) && ISWORD(q->n_type)) {
			l = q->n_op;
			if (l == RS || l == DIV || l == MOD || l == ASSIGN ||
			    ((dope[l] & CALLFLG)))
				return p;	/* its type matters */
			q->n_type = p->n_type;
			return q;
		}
		if (ISQUAD(p->n_type) && ISQUAD(q->n_type)) {
			l = q->n_op;
			if (l == RS || l == DIV || l == MOD || l == ASSIGN ||
			    ((dope[l] & CALLFLG)))
				return p;
			q->n_type = p->n_type;
			return q;
		}
		/* Only the low words matter for the low words of these. */
		if ((ISWORD(p->n_type) && ISLONG(q->n_type)) ||
		    (words(p->n_type) < 4 && !ISFLT(p->n_type) &&
		    ISQUAD(q->n_type))) {
			switch (q->n_op) {
			case PLUS: case MINUS: case MUL: case AND: case OR:
			case ER:
				q->n_right = tidy(node(SCONV, p->n_type,
				    q->n_right, NULL));
				/* FALLTHROUGH */
			case COMPL: case UMINUS:
				q->n_left = tidy(node(SCONV, p->n_type,
				    q->n_left, NULL));
				q->n_type = p->n_type;
				return tidy(q);
			case SCONV:
				if (ISWORD(q->n_left->n_type) ||
				    ISLONG(q->n_left->n_type)) {
					q->n_type = p->n_type;
					return tidy(q);
				}
				break;
			case ICON:
				if (ISWORD(p->n_type) && ISCONST(q))
					setlval(q, VALUE(q));
				else if (ISCONST(q))
					setlval(q, p->n_type == ULONG ?
					    getlval(q) & 0xffffffff :
					    (int)getlval(q));
				else if (!ISWORD(p->n_type))
					break;
				q->n_type = p->n_type;
				return q;
			}
		}
		return p;
	case MINUS:
		if (ISWORD(p->n_type) && ISCONST(p->n_right) &&
		    VALUE(p->n_right) != -32768)
			return tidy(node(PLUS, p->n_type, p->n_left,
			    con(-VALUE(p->n_right))));
		return p;
	case PLUS:
		if (!ISWORD(p->n_type))
			return p;
		if (ISCONST(p->n_left)) {
			q = p->n_left;
			p->n_left = p->n_right;
			p->n_right = q;
		}
		if (ISCONST(p->n_right)) {
			TWORD t = p->n_type;

			l = VALUE(p->n_right);
			q = p->n_left;
			if (l == 0 || q->n_op == OREG || q->n_op == ICON ||
			    (q->n_op == PLUS && ISCONST(q->n_right))) {
				p = plus(q, l);
				if (p->n_op == ICON && ISCONST(p))
					setlval(p, VALUE(p));
				p->n_type = t;
			}
		}
		return p;
	case UMUL:
		q = p->n_left;
		if (q->n_op == ICON) {
			q->n_op = NAME;
			q->n_type = p->n_type;
			q->n_qual = p->n_qual;
			q->n_ap = p->n_ap;
			return q;
		}
		if (q->n_op == ADDROF && ISWORD(p->n_type) &&
		    ISWORD(q->n_left->n_type)) {
			q->n_left->n_type = p->n_type;
			return q->n_left;
		}
		return p;
	case MUL: case AND: case OR: case ER:
		if (ISCONST(p->n_left)) {
			q = p->n_left;
			p->n_left = p->n_right;
			p->n_right = q;
		}
		return p;
	}
	return p;
}

/* A tree without side effects and, with `nomem`, without reading memory. */
static int
pure(NODE *p, int nomem)
{
	int o = p->n_op;

	if (o == ASSIGN || o == STASG || (dope[o] & CALLFLG) || o == XASM)
		return 0;
	if ((o == NAME || o == UMUL) && (nomem || ISVOL(p->n_qual)))
		return 0;
	if (optype(o) != LTYPE && !pure(p->n_left, nomem))
		return 0;
	return optype(o) != BITYPE || pure(p->n_right, nomem);
}

static int
has_call(NODE *p)
{
	return (dope[p->n_op] & CALLFLG) ||
	    (optype(p->n_op) != LTYPE && has_call(p->n_left)) ||
	    (optype(p->n_op) == BITYPE && has_call(p->n_right));
}

/* Is it known to be from 0 to 32767? Signed overflow does not happen. */
static int
nonneg(NODE *p)
{
	int uns = ISUNSIGNED(p->n_type);

	if (ISPTR(p->n_type) && !ISFTN(DECREF(p->n_type)) && p->n_op != ICON)
		return 1;		/* RAM ends at 24576 */
	switch (p->n_op) {
	case ICON: return !ISCONST(p) || VALUE(p) >= 0;
	case OREG: return 1;
	case TEMP: return temp(p)->nonneg;
	case PLUS:
	case MUL: return !uns && nonneg(p->n_left) && nonneg(p->n_right);
	case AND: return nonneg(p->n_left) || nonneg(p->n_right);
	case OR:
	case ER: return nonneg(p->n_left) && nonneg(p->n_right);
	case RS:
		return nonneg(p->n_left) || (uns && ISCONST(p->n_right) &&
		    VALUE(p->n_right) > 0);
	case DIV:
		return nonneg(p->n_left) && (uns || nonneg(p->n_right));
	case MOD:
		return nonneg(p->n_left) || (uns && nonneg(p->n_right));
	case ASSIGN: return nonneg(p->n_right);
	case SCONV: return ISWORD(p->n_left->n_type) && nonneg(p->n_left);
	}
	return 0;
}

/*
 * An easy operand is one that can be found without D. easy() tells the number
 * of instructions, operand() makes them and tells whether the value is then in
 * A or in M: it returns 0 or C_MEM, to be added to a computation.
 */
static int
is_address(NODE *p)
{
	return p->n_op == ICON || p->n_op == OREG || p->n_op == ADDROF ||
	    (p->n_op == PLUS && ISCONST(p->n_right));
}

static int
easy(NODE *p)
{
	int n;

	switch (p->n_op) {
	case ICON:
		return ISCONST(p) && VALUE(p) < 0 ? 2 : 1;
	case CELL:
	case NAME:
		return 1;
	case TEMP:
		return temp(p)->place >= 0 ? 2 : 1;
	case OREG:
		return 3;
	case ADDROF:
		return 3;
	case UMUL:
		n = easy(p->n_left);
		return n + !is_address(p->n_left);
	case SCONV:
	case PCONV:
		if (ISWORD(p->n_type) && ISWORD(p->n_left->n_type))
			return easy(p->n_left);
		return HARD;
	case PLUS:
		if (!ISCONST(p->n_right) || abs(VALUE(p->n_right)) > 3 ||
		    is_address(p->n_left) || (n = easy(p->n_left)) >= HARD)
			return HARD;
		return n + abs(VALUE(p->n_right));
	}
	return HARD;
}

static int
operand(NODE *p)
{
	int m, n;

	switch (p->n_op) {
	case ICON:
		if (!ISCONST(p))
			load(O_SYM, (int)getlval(p), p->n_name);
		else if (VALUE(p) >= 0)
			load(O_CONST, VALUE(p), NULL);
		else {
			load(O_CONST, ~VALUE(p), NULL);
			op(TO_A, C_NOTA);
		}
		return 0;
	case CELL:
		load(O_CELL, p->n_rval, NULL);
		return C_MEM;
	case NAME:
		if (p->n_name[0])
			load(O_SYM, (int)getlval(p), p->n_name);
		else if (VALUE(p) >= 0)
			load(O_CONST, VALUE(p), NULL);
		else {
			load(O_CONST, ~VALUE(p), NULL);
			op(TO_A, C_NOTA);
		}
		return C_MEM;
	case TEMP:
		if (temp(p)->place >= 0)
			load(O_FRAME, temp(p)->place, NULL);
		else
			load(O_CELL, temp(p)->cell[0], NULL);
		return C_MEM;
	case OREG:
		load(O_FRAME, (int)getlval(p), NULL);
		return 0;
	case ADDROF:
		load(O_FRAME, temp(p->n_left)->place, NULL);
		return 0;
	case UMUL:
		if (operand(p->n_left))
			op(TO_A, C_A + C_MEM);
		return C_MEM;
	case SCONV:
	case PCONV:
		return operand(p->n_left);
	case PLUS:
		n = VALUE(p->n_right);
		m = operand(p->n_left);
		op(TO_A, (n > 0 ? C_AINC : C_ADEC) + m);
		for (n = abs(n) - 1; n > 0; n--)
			op(TO_A, VALUE(p->n_right) > 0 ? C_AINC : C_ADEC);
		return 0;
	}
	cerror("operand %d", p->n_op);
	return 0;
}

static void gen(NODE *, int dest);
static void assign(NODE *, NODE *, int dest);
static void call(NODE *, NODE *result);
static void split(NODE *, NODE **lo, NODE **hi);
static void float_to_a(NODE *);
static NODE *location(NODE *);
static NODE *words_of(NODE *);
static void to_a(NODE *);
static void copy_words(NODE *to, NODE *from, int n);

/* Compute into A for sure: gen() for TO_A may leave nothing to do. */
static void
constant(int v, int dest)
{
	if (v == 0 || v == 1 || v == -1)
		op(dest, v == 0 ? C_0 : v == 1 ? C_1 : C_M1);
	else if (v > 0) {
		load(O_CONST, v, NULL);
		if (dest & ~TO_A)
			op(dest, C_A);
	} else {
		load(O_CONST, ~v, NULL);
		op(dest, C_NOTA);
	}
}

/* Find the word that p names: afterwards it is M. May use D. */
static void
to_memory(NODE *p)
{
	if (easy(p) < HARD)
		operand(p);
	else
		gen(p->n_left, TO_A);
}

/* dest = comp of p, where comp is C_NOTA, C_NEGA, C_AINC or C_ADEC */
static void
unary(NODE *p, int comp, int dest)
{
	static const char on_d[] = { [C_NOTA] = C_NOTD, [C_NEGA] = C_NEGD,
	    [C_AINC] = C_DINC, [C_ADEC] = C_DDEC };

	if (easy(p) < HARD)
		op(dest, comp + operand(p))->vol = ISVOL(p->n_qual);
	else if (p->n_op == UMUL) {
		gen(p->n_left, TO_A);
		op(dest, comp + C_MEM)->vol = ISVOL(p->n_qual);
	} else {
		gen(p, TO_D);
		op(dest, on_d[comp]);
	}
}

/* Evaluate p now, for use in several places. */
static NODE *
keep(NODE *p)
{
	int c;

	if (p->n_op == CELL || ISCONST(p) || (easy(p) < HARD && pure(p, 1)))
		return p;
	gen(p, TO_D);
	store(c = new_cell());
	return cell(c);
}

/* dest = l comp r */
static void
binary(int o, NODE *l, NODE *r, int dest)
{
	int c, m, commutes = o != MINUS;
	int comp = o == PLUS ? C_DADDA : o == MINUS ? C_DSUBA :
	    o == AND ? C_DANDA : C_DORA;

	if (o == PLUS && ISCONST(r)) {
		c = VALUE(r);
		if (c == 1 || c == -1) {
			unary(l, c == 1 ? C_AINC : C_ADEC, dest);
			return;
		}
		if (c < 0 && c != -32768) {
			gen(l, TO_D);
			load(O_CONST, -c, NULL);
			op(dest, C_DSUBA);
			return;
		}
	}
	if (o == MINUS && ISCONST(l) && VALUE(l) == 0) {
		unary(r, C_NEGA, dest);
		return;
	}
	if (easy(r) < HARD && !(commutes && ISCONST(l))) {
		gen(l, TO_D);
		m = operand(r);
		op(dest, comp + m)->vol = ISVOL(r->n_qual);
	} else if (easy(l) < HARD) {
		gen(r, TO_D);
		m = operand(l);
		op(dest, (commutes ? comp : C_ASUBD) + m)->vol =
		    ISVOL(l->n_qual);
	} else {
		c = new_cell();
		if (has_call(l) && !has_call(r)) {
			gen(l, TO_D);
			store(c);
			gen(r, TO_D);
			load(O_CELL, c, NULL);
			op(dest, (commutes ? comp : C_ASUBD) + C_MEM);
		} else {
			gen(r, TO_D);
			store(c);
			gen(l, TO_D);
			load(O_CELL, c, NULL);
			op(dest, comp + C_MEM);
		}
	}
}

/* D *= 2^n */
static void
double_d(int n)
{
	int c;

	if (n == 0)
		return;
	c = new_cell();
	while (n--) {
		store(c);
		op(TO_D, C_DADDA + C_MEM);
	}
}

/*
 * Multiply D by n > 0 with additions: `do_it` makes the instructions, else
 * only their number is found. `x` is a cell that has the original value.
 */
static int
times(int n, int x, int do_it)
{
	static short cost[2048], how[2048];
	int f, c, k, low;

	for (k = 0; n % 2 == 0 && n > 1; k++)
		n /= 2;
	if (n >= 2048)
		return HARD;
	if (n > 1 && cost[n] == 0) {
		cost[n] = times(n - 1, 0, 0) + 2;
		how[n] = 1;
		if (n + 1 < 2048 && (n + 1) % 4 == 0 &&
		    (c = times(n + 1, 0, 0) + 2) < cost[n]) {
			cost[n] = c;
			how[n] = -1;
		}
		for (f = 3; f <= n && f < 12; f += 2)
			if (n % f == 0 && (c = times(n / f, 0, 0) + f + 1) <
			    cost[n]) {
				cost[n] = c;
				how[n] = f;
			}
	}
	low = n > 1 ? cost[n] : 0;
	if (do_it && n > 1) {
		f = how[n];
		if (f == 1 || f == -1) {
			times(n - f, x, 1);
			load(O_CELL, x, NULL);
			op(TO_D, (f == 1 ? C_DADDA : C_DSUBA) + C_MEM);
		} else {
			times(n / f, x, 1);
			store(new_cell());
			while (--f)
				op(TO_D, C_DADDA + C_MEM);
		}
	}
	if (do_it)
		double_d(k);
	return low + (k ? 2 * k + 1 : 0);
}

/* RAM[2] = l, RAM[3] = r */
static void
arguments(NODE *l, NODE *r)
{
	int c;

	if (easy(r) < HARD) {
		gen(l, TO_D);
		store(2);
		gen(r, TO_D);
		store(3);
		return;
	}
	c = new_cell();
	if (easy(l) < HARD) {
		gen(r, TO_D);
		store(3);
		gen(l, TO_D);
		store(2);
	} else {
		gen(r, TO_D);
		store(c);
		gen(l, TO_D);
		store(2);
		load(O_CELL, c, NULL);
		op(TO_D, C_A + C_MEM);
		store(3);
	}
}

/* Compute an expression of one word into A, D or both. */
static void
gen(NODE *p, int dest)
{
	NODE *l = p->n_left, *r = p->n_right, *lo, *hi;
	int m, n, uns = ISUNSIGNED(p->n_type) || ISPTR(p->n_type);
	int c, o = p->n_op;

	if (!ISWORD(p->n_type) && p->n_op != CELL)
		cerror("gen: type %x of %s", p->n_type, opst[p->n_op]);
	if (ISCONST(p)) {
		constant(VALUE(p), dest);
		return;
	}
	if (easy(p) < HARD && (o != PLUS || dest == TO_A)) {
		m = operand(p);
		if (m || (dest & TO_D))
			op(dest, C_A + m)->vol = ISVOL(p->n_qual);
		return;
	}
	switch (o) {
	case UMUL:
		gen(l, TO_A);
		op(dest, C_A + C_MEM)->vol = ISVOL(p->n_qual);
		return;
	case PLUS: case MINUS: case AND: case OR:
		binary(o, l, r, dest);
		return;
	case ER:
		if (ISCONST(r) && VALUE(r) == -1) {
			unary(l, C_NOTA, dest);
			return;
		}
		/* (l | r) - (l & r) */
		r = keep(r);
		l = keep(l);
		c = new_cell();
		binary(AND, l, r, TO_D);
		store(c);
		binary(OR, l, r, TO_D);
		load(O_CELL, c, NULL);
		op(dest, C_DSUBA + C_MEM);
		return;
	case UMINUS: unary(l, C_NEGA, dest); return;
	case COMPL: unary(l, C_NOTA, dest); return;
	case LS:
		if (ISCONST(r) && (n = VALUE(r)) >= 0 && n < 16 &&
		    n <= (hack_opt == 2 ? 5 : 9)) {
			gen(l, TO_D);
			double_d(n);
			break;
		}
		arguments(l, r);
		help("__hack_shl16", 1 << 2 | 1 << 3);
		break;
	case RS:
		arguments(l, r);
		help(uns ? "__hack_shru16" : "__hack_shrs16", 1 << 2 | 1 << 3);
		break;
	case MUL:
		if (ISCONST(r) && (n = VALUE(r)) != 0 && n != -32768 &&
		    times(abs(n), 0, 0) <= (hack_opt == 2 ? 12 : 26)) {
			gen(l, TO_D);
			c = 0;
			if (abs(n) & (abs(n) - 1))
				store(c = new_cell());
			times(abs(n), c, 1);
			if (n < 0)
				op(TO_D, C_NEGD);
			break;
		}
		arguments(l, r);
		help("__hack_mul16", 1 << 2 | 1 << 3);
		break;
	case DIV:
	case MOD:
		if (nonneg(l) && nonneg(r))
			uns = 1;
		if (uns && ISCONST(r) && VALUE(r) > 0 &&
		    (VALUE(r) & VALUE(r) - 1) == 0) {
			n = VALUE(r);
			if (o == MOD) {
				binary(AND, l, con(n - 1), dest);
				return;
			}
			for (m = 0; n > 1; m++)
				n /= 2;
			gen(node(RS, UNSIGNED, l, con(m)), dest);
			return;
		}
		arguments(l, r);
		help(uns ? "__hack_divu16" : "__hack_divs16", 1 << 2 | 1 << 3);
		load(O_CELL, o == DIV ? 2 : 3, NULL);
		op(dest, C_A + C_MEM);
		return;
	case PCONV:
	case SCONV:
		if (ISWORD(l->n_type)) {
			gen(l, dest);
			return;
		}
		if (ISFLT(l->n_type)) {
			float_to_a(l);
			help("__hack_ftoi", 0);
			load(O_SYM, 0, "__hack_v_fa");
			op(dest, C_A + C_MEM);
			return;
		}
		if (ISQUAD(l->n_type)) {
			gen(mem(words_of(l), ISVOL(l->n_qual)), dest);
			return;
		}
		split(l, &lo, &hi);
		gen(lo, dest);
		return;
	case ASSIGN:
		assign(l, r, TO_D);
		break;
	case STASG:
		m = p->n_ap->iarg(0);
		l = l->n_op == UMUL ? l->n_left : location(l);
		if (easy(l) >= HARD || !pure(l, 1))
			l = keep(l);
		copy_words(l, r, m);
		gen(l, dest);
		return;
	case CALL: case UCALL: case STCALL: case USTCALL:
		if (o == STCALL || o == USTCALL) {
			r = place(frame_size);
			frame_size += p->n_ap->iarg(0);
			call(p, r);
			gen(r, dest);
			return;
		}
		if (strcmp(l->n_name, "__va_start") == 0 && l->n_op == ICON) {
			gen(place(hack_last_param), dest);
			return;
		}
		call(p, NULL);
		load(O_CELL, 13, NULL);
		op(dest, C_A + C_MEM);
		return;
	default:
		cerror("gen: %s", opst[o] ? opst[o] : "?");
	}
	if (dest != TO_D)		/* the result is in D */
		op(dest & ~TO_D, C_D);
}

/* Add n to p, a word that is easy: M = M + n */
static void
add_to(NODE *p, int n)
{
	operand(p);
	op(TO_M, (n > 0 ? C_AINC : C_ADEC) + C_MEM)->vol = ISVOL(p->n_qual);
}

/* The variable that p, a temporary, stands for: its number + 1, or 0 */
static int
variable(NODE *p)
{
	int v;

	for (v = 0; p->n_op == TEMP && v < nvariables; v++)
		if (variables[v].temp == p->n_rval)
			return v + 1;
	return 0;
}

/* The instructions after `start` have assigned r to l. */
static void
assigned(struct ins *start, NODE *l, NODE *r)
{
	struct ins *i, *a = NULL;
	struct temp *t;
	int v = variable(l);
	CONSZ c;

	if (v == 0)
		return;
	t = temp(l);
	for (i = start->next; i != &code; i = i->next) {
		if (i->kind == I_C && (i->dest & TO_M) && a && i->var == 0 &&
		    a->op.kind == O_CELL && (a->op.val == t->cell[0] ||
		    a->op.val == t->cell[1]))
			i->var = v;
		if (i->kind == I_A)
			a = i;
		else if (i->kind != I_C || (i->dest & TO_A))
			a = NULL;
	}
	i = add(I_VAL);
	i->what = V_SET;
	i->var = v;
	i->first = variables[v - 1].param && !t->set;
	t->set = 1;
	if (ISCONST(r)) {
		c = getlval(r);
		i->n = words(l->n_type);
		i->value[0] = (short)c;
		i->value[1] = (short)(c >> 16);
	}
}

static void assign1(NODE *, NODE *, int);

/* l = r for one word; with dest = TO_D, D is the value afterwards. */
static void
assign(NODE *l, NODE *r, int dest)
{
	struct ins *start = code.prev;

	assign1(l, r, dest);
	assigned(start, l, r);
}

static void
assign1(NODE *l, NODE *r, int dest)
{
	int vol = ISVOL(l->n_qual), m, v, o = r->n_op, c;
	NODE *x, *y;

	while (o == SCONV && ISWORD(r->n_type) && ISWORD(r->n_left->n_type)) {
		r = r->n_left;
		o = r->n_op;
	}
	/* l = l op y in place */
	if ((o == PLUS || o == MINUS || o == AND || o == OR || o == COMPL ||
	    o == UMINUS) && hack_opt && ISWORD(r->n_type)) {
		int un = 0;

		x = r->n_left;
		y = optype(o) == BITYPE ? r->n_right : NULL;
		if (o == PLUS && ISCONST(y) && abs(VALUE(y)) == 1)
			un = VALUE(y) > 0 ? C_AINC : C_ADEC;
		else if (y == NULL)
			un = o == COMPL ? C_NOTA : C_NEGA;
		if (un && same(l, x) && pure(l, 0) + vol) {
			to_memory(l);
			op(TO_M | dest, un + C_MEM)->vol = vol;
			return;
		}
		if (y && o != MINUS && same(l, y) && !same(l, x)) {
			y = x;
			x = r->n_right;
		}
		if (y && same(l, x) && pure(l, 0)) {
			int comp = o == PLUS ? C_DADDA : o == MINUS ? C_ASUBD :
			    o == AND ? C_DANDA : C_DORA;

			c = -1;
			if (easy(l) >= HARD) {
				gen(l->n_left, TO_D);
				store(c = new_cell());
				l = node(UMUL, l->n_type, cell(c), NULL);
			}
			if (o == PLUS && ISCONST(y) && VALUE(y) < 0) {
				y = con(-VALUE(y));
				comp = C_ASUBD;
			}
			gen(y, TO_D);
			operand(l);
			op(TO_M | dest, comp + C_MEM)->vol = vol;
			return;
		}
		if (y && o == MINUS && same(l, y) && easy(l) < HARD &&
		    pure(l, 0)) {
			gen(x, TO_D);
			operand(l);
			op(TO_M | dest, C_DSUBA + C_MEM);
			return;
		}
	}
	if (ISCONST(r) && (v = VALUE(r), v == 0 || v == 1 || v == -1)) {
		to_memory(l);
		op(TO_M | dest, v == 0 ? C_0 : v == 1 ? C_1 : C_M1)->vol = vol;
		return;
	}
	if (easy(l) < HARD) {
		gen(r, TO_D);
		operand(l);
		op(TO_M, C_D)->vol = vol;
		return;
	}
	if (easy(r) < HARD && pure(r, 0) && dest == 0) {
		/* D = address + r, A = D - r, M = D - A */
		gen(l->n_left, TO_D);
		m = operand(r);
		op(TO_D, C_DADDA + m);
		op(TO_A, C_DSUBA + m);
		op(TO_M, C_DSUBA)->vol = vol;
		return;
	}
	if (has_call(r) && !has_call(l)) {
		gen(r, TO_D);
		store(c = new_cell());
		assign(l, cell(c), 0);
		if (dest) {
			load(O_CELL, c, NULL);
			op(TO_D, C_A + C_MEM);
		}
		return;
	}
	gen(l->n_left, TO_D);
	store(c = new_cell());
	gen(r, TO_D);
	load(O_CELL, c, NULL);
	op(TO_A, C_A + C_MEM);
	op(TO_M, C_D)->vol = vol;
}

/* Values of two words */

static void
new_pair(NODE **lo, NODE **hi)
{
	*lo = cell(new_cell());
	*hi = cell(new_cell());
}

/* Make sure that lo and hi are not changed by a store to memory. */
static void
settle(NODE **lo, NODE **hi)
{
	NODE *t;

	if (!ISCONST(*lo) && (*lo)->n_op != CELL) {
		assign(t = cell(new_cell()), *lo, 0);
		*lo = t;
	}
	if (!ISCONST(*hi) && (*hi)->n_op != CELL) {
		assign(t = cell(new_cell()), *hi, 0);
		*hi = t;
	}
}

/* Does p use the cell c? */
static int
contains(NODE *p, NODE *c)
{
	return (c->n_op == CELL && same(p, c)) ||
	    (optype(p->n_op) != LTYPE && contains(p->n_left, c)) ||
	    (optype(p->n_op) == BITYPE && contains(p->n_right, c));
}

/* Can computing p, a word, need a helper, which changes RAM[2..4] and RAM[9]? */
static int
helped(NODE *p)
{
	int o = p->n_op;

	return o == LS || o == RS || o == MUL || o == DIV || o == MOD ||
	    o == STASG || o == XASM || (dope[o] & CALLFLG) ||
	    ((o == SCONV || o == PCONV) && !ISWORD(p->n_left->n_type)) ||
	    (optype(o) != LTYPE && helped(p->n_left)) ||
	    (optype(o) == BITYPE && helped(p->n_right));
}

/* Call a helper on two longs, for a result in RAM[2:3] or RAM[4]:RAM[9] */
static void
long_helper(char *name, NODE *l, NODE *r, int second)
{
	NODE *al, *ah, *bl, *bh;

	split(r, &bl, &bh);
	if (has_call(l) || !pure(l, 0))
		settle(&bl, &bh);
	split(l, &al, &ah);
	/* before the first argument is in its place */
	if (helped(bl) || helped(bh))
		settle(&bl, &bh);
	if (helped(ah))
		settle(&al, &ah);
	assign(cell(2), al, 0);
	assign(cell(3), ah, 0);
	assign(cell(4), bl, 0);
	if (second)
		assign(cell(9), bh, 0);
	help(name, 1 << 2 | 1 << 3 | 1 << 4 | second << 9);
}

/*
 * hi:lo += n where n is easy and from 0 to 32767 (or -=): the high word changes
 * if the low one passed 0.
 */
static void
add_word(NODE *lo, NODE *hi, NODE *n, int minus)
{
	int l = new_label();

	if (ISCONST(n) && VALUE(n) == 1) {
		if (minus) {
			operand(lo);
			op(TO_D, C_A + C_MEM);
			op(TO_M, C_ADEC + C_MEM);
		} else {
			operand(lo);
			op(TO_M | TO_D, C_AINC + C_MEM);
		}
		jump(JNE, l);
	} else {
		gen(n, TO_D);
		operand(lo);
		op(TO_M | TO_D, (minus ? C_ASUBD : C_DADDA) + C_MEM);
		jump(minus ? JGE : JLT, l);
		op(TO_D, (minus ? C_DADDA : C_DSUBA) + operand(n));
		jump(minus ? JLT : JGE, l);
	}
	add_to(hi, minus ? -1 : 1);
	label(l);
}

/* The two words of p, as trees that can be used until the next assignment. */
static void
split(NODE *p, NODE **lo, NODE **hi)
{
	NODE *l, *r, *bl, *bh, *t;
	int n, c, vol = ISVOL(p->n_qual), uns = p->n_type == ULONG;
	struct temp *tp;
	struct ins *start;

	if (ISWORD(p->n_type)) {	/* extend it */
		*lo = p;
		if (ISUNSIGNED(p->n_type) || ISPTR(p->n_type) || nonneg(p) ||
		    p->n_type == BOOL) {
			*hi = con(0);
			return;
		}
		if (ISCONST(p)) {
			*hi = con(VALUE(p) < 0 ? -1 : 0);
			return;
		}
		new_pair(lo, hi);
		gen(p, TO_D);
		load(O_CELL, (*lo)->n_rval, NULL);
		op(TO_M, C_D);
		load(O_CELL, (*hi)->n_rval, NULL);
		op(TO_M, C_M1);
		jump(JLT, n = new_label());
		load(O_CELL, (*hi)->n_rval, NULL);
		op(TO_M, C_0);
		label(n);
		return;
	}
	if (INMEMORY(p->n_type))
		cerror("split: four words");
	switch (p->n_op) {
	case ICON:
		*lo = con((int)getlval(p));
		*hi = con((int)(getlval(p) >> 16));
		if (!ISCONST(p)) {
			*lo = copy(p);
			(*lo)->n_type = INT;
			*hi = con(0);
		}
		return;
	case NAME:
		*lo = copy(p);
		(*lo)->n_type = INT;
		*hi = copy(*lo);
		setlval(*hi, getlval(p) + 1);
		return;
	case TEMP:
		tp = temp(p);
		if (tp->place >= 0) {
			*lo = mem(place(tp->place), 0);
			*hi = mem(place(tp->place + 1), 0);
			return;
		}
		*lo = cell(tp->cell[0]);
		*hi = cell(tp->cell[1]);
		return;
	case UMUL:
		l = p->n_left;
		if (easy(l) >= HARD || easy(plus(l, 1)) >= HARD || !pure(l, 0))
			l = keep(l);
		*lo = mem(l, vol);
		*hi = mem(plus(l, 1), vol);
		return;
	case ASSIGN:
		l = p->n_left;
		if (l->n_op == UMUL && (!pure(l->n_left, 0) ||
		    easy(plus(l->n_left, 1)) >= HARD))
			l->n_left = keep(l->n_left);
		split(p->n_right, &bl, &bh);
		split(l, lo, hi);
		start = code.prev;
		/* Not to change what is still to be read */
		r = p->n_right;
		if (contains(bh, *lo) || (l->n_op != TEMP && !pure(bh, 1) &&
		    r->n_op != NAME && r->n_op != UMUL && r->n_op != TEMP))
			settle(&bl, &bh);
		assign(*lo, bl, 0);
		assign(*hi, bh, 0);
		assigned(start, l, p->n_right);
		if (l->n_op != TEMP) {
			*lo = bl;
			*hi = bh;
			if (!pure(bl, 1) || !pure(bh, 1))
				split(l, lo, hi);
		}
		return;
	case CALL:
	case UCALL:
		call(p, NULL);
		new_pair(lo, hi);
		assign(*lo, cell(13), 0);
		assign(*hi, cell(9), 0);
		return;
	}
	if (p->n_type == FLOAT) {
		if (p->n_op == UMINUS) {
			split(p->n_left, lo, hi);
			*hi = node(PLUS, INT, *hi, con(-32768));
			return;
		}
		float_to_a(p);
		help("__hack_fnarrow", 0);
		new_pair(lo, hi);
		load(O_SYM, 0, "__hack_v_fa");
		op(TO_D, C_A + C_MEM);
		store((*lo)->n_rval);
		load(O_SYM, 1, "__hack_v_fa");
		op(TO_D, C_A + C_MEM);
		store((*hi)->n_rval);
		return;
	}
	l = p->n_left;
	r = p->n_right;
	switch (p->n_op) {
	case SCONV:
	case PCONV:
		if (ISFLT(l->n_type)) {
			float_to_a(l);
			help("__hack_ftoi", 0);
			new_pair(lo, hi);
			load(O_SYM, 0, "__hack_v_fa");
			op(TO_D, C_A + C_MEM);
			store((*lo)->n_rval);
			load(O_SYM, 1, "__hack_v_fa");
			op(TO_D, C_A + C_MEM);
			store((*hi)->n_rval);
			return;
		}
		if (ISQUAD(l->n_type)) {
			t = words_of(l);
			*lo = mem(t, ISVOL(l->n_qual));
			*hi = mem(plus(t, 1), ISVOL(l->n_qual));
			return;
		}
		split(l, lo, hi);
		return;
	case COMPL:
		split(l, lo, hi);
		settle(lo, hi);
		*lo = node(COMPL, INT, *lo, NULL);
		*hi = node(COMPL, INT, *hi, NULL);
		return;
	case UMINUS:
		split(l, &bl, &bh);
		new_pair(lo, hi);
		assign(*hi, node(COMPL, INT, bh, NULL), 0);
		assign(*lo, node(UMINUS, INT, bl, NULL), TO_D);
		jump(JNE, n = new_label());
		add_to(*hi, 1);
		label(n);
		return;
	case AND:
	case OR:
	case ER:
		split(r, &bl, &bh);
		if (!pure(l, 0) || p->n_op == ER)
			settle(&bl, &bh);
		split(l, lo, hi);
		settle(lo, hi);
		*lo = tidy(node(p->n_op, INT, *lo, bl));
		*hi = tidy(node(p->n_op, INT, *hi, bh));
		if (p->n_op == ER)
			settle(lo, hi);
		return;
	case PLUS:
	case MINUS:
		/* Adding one word, or a constant */
		n = p->n_op == MINUS;
		if (n == 0 && l->n_op == SCONV && ISWORD(l->n_left->n_type) &&
		    r->n_op != ICON) {
			t = l;
			l = r;
			r = t;
		}
		t = NULL;
		if (ISCONST(r)) {
			CONSZ v = (int)getlval(r);

			if (v != 0 && v > -32768 && v < 32768) {
				t = con((int)(v < 0 ? -v : v));
				n ^= v < 0;
			}
		} else if (r->n_op == SCONV && ISWORD(r->n_left->n_type) &&
		    nonneg(r->n_left))
			t = keep(r->n_left);
		if (t) {
			split(l, &bl, &bh);
			new_pair(lo, hi);
			assign(*lo, bl, 0);
			assign(*hi, bh, 0);
			add_word(*lo, *hi, t, n);
			return;
		}
		long_helper(n ? "__hack_sub32" : "__hack_add32", l, r, 1);
		break;
	case MUL:
		long_helper("__hack_mul32", l, r, 1);
		break;
	case LS:
	case RS:
		if (ISCONST(r)) {
			c = VALUE(r);
			if (c >= 16 && c < 32) {
				split(l, lo, hi);
				settle(lo, hi);
				if (p->n_op == LS) {
					*hi = tidy(node(LS, INT, *lo,
					    con(c - 16)));
					*lo = con(0);
					if (c > 16)
						settle(lo, hi);
					else
						(*hi) = (*hi)->n_left;
					return;
				}
				t = *hi;
				if (uns)
					*hi = con(0);
				else {
					split(node(SCONV, INT, t, NULL), &t,
					    hi);
				}
				*lo = t;
				if (c > 16) {
					*lo = node(RS, uns ? UNSIGNED : INT, t,
					    con(c - 16));
					settle(lo, hi);
				}
				return;
			}
			if (c == 1 && p->n_op == LS) {
				split(l, &bl, &bh);
				settle(&bl, &bh);
				new_pair(lo, hi);
				gen(bh, TO_D);
				op(TO_D, C_DADDA + operand(bh));
				store((*hi)->n_rval);
				gen(bl, TO_D);
				jump(JGE, n = new_label());
				add_to(*hi, 1);
				label(n);
				op(TO_D, C_DADDA + operand(bl));
				store((*lo)->n_rval);
				return;
			}
		}
		if (!ISWORD(r->n_type))
			r = node(SCONV, INT, r, NULL);
		c = p->n_op == RS;
		r = node(SCONV, ULONG, tidy(r), NULL);
		r->n_left->n_type = UNSIGNED;
		long_helper(c ? uns ? "__hack_shru32" : "__hack_shrs32" :
		    "__hack_shl32", l, r, 0);
		break;
	case DIV:
	case MOD:
		long_helper(uns ? "__hack_divu32" : "__hack_divs32", l, r, 1);
		if (p->n_op == MOD) {
			new_pair(lo, hi);
			assign(*lo, cell(4), 0);
			assign(*hi, cell(9), 0);
			return;
		}
		break;
	default:
		cerror("split: %s", opst[p->n_op] ? opst[p->n_op] : "?");
	}
	new_pair(lo, hi);
	assign(*lo, cell(2), 0);
	assign(*hi, cell(3), 0);
}

/* Floating point and 64-bit integers: in the accumulators __hack_v_fa and
 * __hack_v_fb */

static NODE *
accumulator(int b, int n)
{
	NODE *p = node(NAME, INT, NULL, NULL);

	p->n_name = b ? "__hack_v_fb" : "__hack_v_fa";
	setlval(p, n);
	return p;
}

/* Is p a 64-bit constant, or an integer of one or two words made 64 bits? */
static int
is_small(NODE *p)
{
	return ISQUAD(p->n_type) && (p->n_op == ICON || ((p->n_op == SCONV ||
	    p->n_op == PCONV) && !ISFLT(p->n_left->n_type) &&
	    !ISQUAD(p->n_left->n_type)));
}

/* The four words of such a p, until the next assignment */
static void
extend(NODE *p, NODE **w)
{
	NODE *t;
	TWORD from;
	int i;

	if (p->n_op == ICON) {
		for (i = 0; i < 4; i++)
			w[i] = con(ISCONST(p) || i == 0 ?
			    (int)(getlval(p) >> 16 * i) : 0);
		if (!ISCONST(p)) {
			w[0] = copy(p);
			w[0]->n_type = INT;
		}
		return;
	}
	p = p->n_left;
	from = p->n_type;
	split(p, &w[0], &w[1]);
	w[2] = w[1];
	if (from == ULONG)
		w[2] = con(0);
	else if (from == LONG) {
		settle(&w[0], &w[1]);
		split(w[1], &t, &w[2]);
		w[1] = t;
	}
	w[3] = w[2];
}

/* The address where p, a value of four words, is or is put. */
static NODE *
location(NODE *p)
{
	NODE *q;
	int i;

	switch (p->n_op) {
	case NAME:
		q = copy(p);
		q->n_op = ICON;
		q->n_type = PTR|INT;
		return q;
	case UMUL:
		return p->n_left;
	case TEMP:
		return place(temp(p)->place);
	case ASSIGN:
		if (p->n_left->n_op == UMUL)
			p->n_left->n_left = keep(p->n_left->n_left);
		q = location(p->n_left);
		if (p->n_right->n_op == NAME || p->n_right->n_op == UMUL ||
		    p->n_right->n_op == TEMP || p->n_right->n_op == ASSIGN) {
			copy_words(q, location(p->n_right), 4);
			return q;
		}
		if (is_small(p->n_right)) {
			NODE *w[4];

			if (easy(q) >= HARD || easy(plus(q, 3)) >= HARD)
				q = keep(q);
			extend(p->n_right, w);
			settle(&w[0], &w[1]);
			for (i = 0; i < 4; i++)
				assign(mem(plus(q, i), 0), w[i], 0);
			return q;
		}
		to_a(p->n_right);
		gen(q, TO_D);
		store(2);
		help("__hack_fsta", 1 << 2);
		return q;
	case CALL:
	case UCALL:
		q = place(frame_size);
		frame_size += 4;
		call(p, q);
		return q;
	}
	to_a(p);
	q = place(frame_size);
	frame_size += 4;
	gen(q, TO_D);
	store(2);
	help("__hack_fsta", 1 << 2);
	return q;
}

/* The address of p, a 64-bit integer, such that all of its words are easy */
static NODE *
words_of(NODE *p)
{
	NODE *q = location(p);

	return easy(q) >= HARD || easy(plus(q, 3)) >= HARD || !pure(q, 1) ?
	    keep(q) : q;
}

/* Does computing p need the accumulators? */
static int
has_float(NODE *p)
{
	return ISFLT(p->n_type) || ISQUAD(p->n_type) ||
	    (optype(p->n_op) != LTYPE && has_float(p->n_left)) ||
	    (optype(p->n_op) == BITYPE && has_float(p->n_right));
}

/* Can p be loaded while the first accumulator is in use? */
static int
is_leaf(NODE *p)
{
	return p->n_op == NAME || p->n_op == TEMP || p->n_op == UMUL &&
	    !has_call(p) && pure(p, 0) && !has_float(p->n_left);
}

/* Load what is in memory into accumulator b, as a double. */
static void
load_float(NODE *p, int b)
{
	NODE *lo, *hi;

	if (p->n_type == FLOAT) {
		split(p, &lo, &hi);
		assign(accumulator(b, 0), lo, 0);
		assign(accumulator(b, 1), hi, 0);
		help(b ? "__hack_fwideb" : "__hack_fwidea", 0);
		return;
	}
	gen(location(p), TO_D);
	store(2);
	help(b ? "__hack_fldb" : "__hack_flda", 1 << 2);
}

/* Both operands: l in a, r in b */
static void
load_both(NODE *l, NODE *r)
{
	NODE *t, *w[4];
	int i;

	if (is_leaf(r)) {
		to_a(l);
		load_float(r, 1);
		return;
	}
	if (is_small(r) && (r->n_op == ICON ||
	    (pure(r, 0) && !has_float(r->n_left)))) {
		to_a(l);
		extend(r, w);
		for (i = 0; i < 4; i++)
			assign(accumulator(1, i), w[i], 0);
		return;
	}
	if (r->n_type == FLOAT) {	/* a double holds it as well */
		t = node(SCONV, DOUBLE, r, NULL);
		r = t;
	}
	t = location(r);
	if (t->n_op != ICON && t->n_op != OREG)
		t = keep(t);
	to_a(l);
	gen(t, TO_D);
	store(2);
	help("__hack_fldb", 1 << 2);
}

static NODE *
quad(NODE *p)
{
	return ISQUAD(p->n_type) ? p : node(SCONV, ISUNSIGNED(p->n_type) ?
	    ULONGLONG : LONGLONG, p, NULL);
}

/* Compute p, a 64-bit integer, into the first accumulator. */
static void
quad_to_a(NODE *p)
{
	NODE *l = p->n_left, *r = p->n_right, *w[4];
	int i, uns = p->n_type == ULONGLONG;
	char *name;

	if (is_small(p)) {
		extend(p, w);
		for (i = 0; i < 4; i++)
			assign(accumulator(0, i), w[i], 0);
		return;
	}
	switch (p->n_op) {
	case SCONV:
		to_a(l);
		if (ISFLT(l->n_type))
			help("__hack_fto64", 0);
		return;
	case COMPL:
		quad_to_a(quad(l));
		for (i = 0; i < 4; i++)
			assign(accumulator(0, i), node(COMPL, INT,
			    accumulator(0, i), NULL), 0);
		return;
	case UMINUS:
		quad_to_a(quad(l));
		help("__hack_neg64", 0);
		return;
	case LS: case RS:
		if (!ISWORD(r->n_type))
			r = tidy(node(SCONV, INT, r, NULL));
		if (easy(r) >= HARD || !pure(r, 0))
			r = keep(r);
		quad_to_a(quad(l));
		gen(r, TO_D);
		store(2);
		help(p->n_op == LS ? "__hack_shl64" : uns ? "__hack_shru64" :
		    "__hack_shrs64", 1 << 2);
		return;
	case PLUS: name = "__hack_add64"; break;
	case MINUS: name = "__hack_sub64"; break;
	case AND: name = "__hack_and64"; break;
	case OR: name = "__hack_or64"; break;
	case ER: name = "__hack_xor64"; break;
	case MUL: name = "__hack_mul64"; break;
	case DIV: name = uns ? "__hack_divu64" : "__hack_divs64"; break;
	case MOD: name = uns ? "__hack_modu64" : "__hack_mods64"; break;
	default:
		load_float(p, 0);
		return;
	}
	load_both(quad(l), quad(r));
	help(name, 0);
}

/* Compute p, of any type, into the first accumulator as a double. */
static void
float_to_a(NODE *p)
{
	NODE *lo, *hi, *l = p->n_left;

	if (ISQUAD(p->n_type)) {
		quad_to_a(p);
		help(p->n_type == ULONGLONG ? "__hack_ffromu64" :
		    "__hack_ffroms64", 0);
		return;
	}
	if (!ISFLT(p->n_type)) {
		split(p, &lo, &hi);
		assign(accumulator(0, 0), lo, 0);
		assign(accumulator(0, 1), hi, 0);
		help(p->n_type == ULONG ? "__hack_ffromu" : "__hack_ffroms", 0);
		return;
	}
	switch (p->n_op) {
	case SCONV:
		if (p->n_type == FLOAT && ISQUAD(l->n_type)) {
			/* The double between must not round it. */
			quad_to_a(l);
			help("__hack_fsticky64", 0);
			help(l->n_type == ULONGLONG ? "__hack_ffromu64" :
			    "__hack_ffroms64", 0);
			break;
		}
		float_to_a(l);
		if (p->n_type == FLOAT && l->n_type != FLOAT)
			break;
		return;
	case UMINUS:
		float_to_a(l);
		lo = accumulator(0, 3);
		assign(lo, node(PLUS, INT, copy(lo), con(-32768)), 0);
		return;
	case PLUS: case MINUS: case MUL: case DIV:
		load_both(l, p->n_right);
		help(p->n_op == PLUS ? "__hack_fadd" : p->n_op == MINUS ?
		    "__hack_fsub" : p->n_op == MUL ? "__hack_fmul" :
		    "__hack_fdiv", 0);
		if (p->n_type == FLOAT)
			break;
		return;
	default:
		load_float(p, 0);
		return;
	}
	/* Round to single precision. */
	help("__hack_fnarrow", 0);
	help("__hack_fwidea", 0);
}

static void
to_a(NODE *p)
{
	if (ISQUAD(p->n_type))
		quad_to_a(p);
	else
		float_to_a(p);
}

/* Copy n words between two addresses. */
static void
copy_words(NODE *to, NODE *from, int n)
{
	int i;

	if (n <= 0)
		return;
	if (n <= 4) {
		if (easy(to) >= HARD || easy(plus(to, n - 1)) >= HARD)
			to = keep(to);
		if (easy(from) >= HARD || easy(plus(from, n - 1)) >= HARD ||
		    !pure(from, 1))
			from = keep(from);
		for (i = 0; i < n; i++)
			assign(mem(plus(to, i), 0), mem(plus(from, i), 0), 0);
		return;
	}
	arguments(from, to);
	assign(cell(4), con(n), 0);
	help("__hack_copy", 1 << 2 | 1 << 3 | 1 << 4);
}

/* Calls */

static int
push_argument(NODE *p)
{
	NODE *lo, *hi, *q;
	int i, n;

	if (p->n_op == CM) {	/* the last one goes first */
		n = push_argument(p->n_right);
		return n + push_argument(p->n_left);
	}
	q = p->n_left;
	n = p->n_op == STARG ? p->n_ap->iarg(0) : words(p->n_type);
	if (p->n_op == FUNARG && n == 1) {
		if (ISCONST(q) && abs(VALUE(q)) <= 1)
			push(VALUE(q) == 0 ? C_0 : VALUE(q) == 1 ? C_1 : C_M1);
		else {
			gen(q, TO_D);
			push(C_D);
		}
		return 1;
	}
	if (p->n_op == FUNARG && n == 2) {
		split(q, &lo, &hi);
		gen(lo, TO_D);
		push(C_D);
		gen(hi, TO_D);
		push(C_D);
		return 2;
	}
	if (p->n_op == FUNARG)
		q = location(q);
	else if (q->n_op == ADDROF)
		q = location(q->n_left);
	if (n <= 4) {
		if (easy(q) >= HARD || easy(plus(q, n - 1)) >= HARD)
			q = keep(q);
		for (i = 0; i < n; i++) {
			gen(mem(plus(q, i), 0), TO_D);
			push(C_D);
		}
		return n;
	}
	arguments(q, cell(0));		/* to the top of the stack */
	pop(-n);
	assign(cell(4), con(n), 0);
	help("__hack_copy", 1 << 2 | 1 << 3 | 1 << 4);
	return n;
}

/* Call p; `result` is the address for a result in memory. */
static void
call(NODE *p, NODE *result)
{
	NODE *f = p->n_left;
	struct ins *i;
	int n = 0;

	if (optype(p->n_op) == BITYPE)
		n = push_argument(p->n_right);
	if (result) {
		gen(result, TO_D);
		push(C_D);
		n++;
	}
	if (f->n_op != ICON || ISCONST(f)) {
		gen(f, TO_D);
		store(2);
	}
	i = add(I_CALL);
	i->back = new_label();
	i->op.kind = O_SYM;
	i->op.sym = "__hack_icall";
	i->uses = 1 << 2;
	if (f->n_op == ICON && !ISCONST(f)) {
		i->op.sym = f->n_name;
		i->uses = 0;
	}
	pop(n);
}

/* Go to `target` if l `o` r, for words. */
static void
compare(int o, NODE *l, NODE *r, int target)
{
	static const char cond[] = { [EQ] = JEQ, [NE] = JNE, [LE] = JLE,
	    [LT] = JLT, [GE] = JGE, [GT] = JGT, [ULE] = JLE, [ULT] = JLT,
	    [UGE] = JGE, [UGT] = JGT };
	static const char turn[] = { [EQ] = EQ, [NE] = NE, [LE] = GE,
	    [LT] = GT, [GE] = LE, [GT] = LT, [ULE] = UGE, [ULT] = UGT,
	    [UGE] = ULE, [UGT] = ULT };
	int uns = o >= ULE, j, v, end, less, l1, l2;

	if (ISCONST(l) && !ISCONST(r)) {
		NODE *t = l;

		l = r;
		r = t;
		o = turn[o];
	}
	/* Compare with 0 if possible. */
	if (ISCONST(r) && !uns) {
		v = VALUE(r);
		if (v == 1 && (o == LT || o == GE))
			o = o == LT ? LE : GT, r = con(0);
		else if (v == -1 && (o == LE || o == GT))
			o = o == LE ? LT : GE, r = con(0);
	}
	if (ISCONST(r) && VALUE(r) == 0 && uns) {
		if (o == ULT)
			return;
		if (o == UGE) {
			jump(JMP, target);
			return;
		}
		o = o == ULE ? EQ : NE;
		uns = 0;
	}
	j = cond[o];
	if (ISCONST(r) && VALUE(r) == 0) {
		if ((o == LT || o == GE) && nonneg(l)) {
			if (o == GE)
				jump(JMP, target);
			return;
		}
		if (o == EQ || o == NE) {	/* a sum or difference */
			if (l->n_op == PLUS && ISCONST(l->n_right)) {
				r = con(-VALUE(l->n_right));
				l = l->n_left;
				compare(o, l, r, target);
				return;
			}
		}
		gen(l, TO_D);
		jump(j, target);
		return;
	}
	if (o == EQ || o == NE || (nonneg(l) && nonneg(r))) {
		if (ISCONST(r) && VALUE(r) != -32768)
			binary(PLUS, l, con(-VALUE(r)), TO_D);
		else
			binary(MINUS, l, r, TO_D);
		jump(j, target);
		return;
	}
	/* The difference may overflow if the signs differ. */
	end = new_label();
	less = j == JLT || j == JLE;
	if (uns)
		less = !less;		/* what a negative l means */
	if (ISCONST(r) || nonneg(r)) {
		if (easy(r) >= HARD)
			r = keep(r);
		v = ISCONST(r) && VALUE(r) < 0;
		if (easy(l) >= HARD && !ISCONST(r) && !pure(r, 1))
			l = keep(l);
		gen(l, TO_D);
		if (!v && !nonneg(l))
			jump(JLT, less ? target : end);
		else if (v)
			jump(JGE, less ? end : target);
		if (ISCONST(r) && VALUE(r) != -32768) {
			v = VALUE(r);
			if (v == 1)
				op(TO_D, C_DDEC);
			else {
				load(O_CONST, abs(v), NULL);
				op(TO_D, v < 0 ? C_DADDA : C_DSUBA);
			}
		} else
			op(TO_D, C_DSUBA + operand(r));
		jump(j, target);
		label(end);
		return;
	}
	r = keep(r);
	l = keep(l);
	if (nonneg(l)) {
		gen(r, TO_D);
		jump(JLT, less ? end : target);
		op(TO_D, C_ASUBD + operand(l));
		jump(j, target);
		label(end);
		return;
	}
	l1 = new_label();
	l2 = new_label();
	gen(r, TO_D);
	jump(JLT, l1);
	gen(l, TO_D);
	jump(JLT, less ? target : end);
	jump(JMP, l2);
	label(l1);
	gen(l, TO_D);
	jump(JGE, less ? end : target);
	label(l2);
	op(TO_D, C_DSUBA + operand(r));
	jump(j, target);
	label(end);
}

static void
branch_on(NODE *p, int target)
{
	NODE *l = p->n_left, *r = p->n_right, *al, *ah, *bl, *bh, *t;
	int o = p->n_op, n, negated, j;

	if (!(dope[o] & LOGFLG)) {
		compare(NE, p, con(0), target);
		return;
	}
	if (ISWORD(l->n_type) && ISWORD(r->n_type)) {
		compare(o, l, r, target);
		return;
	}
	if (ISFLT(l->n_type)) {
		/* The front end turned the condition around: also for NaN. */
		negated = attr_find(p->n_ap, ATTR_FP_SWAPPED) != NULL;
		if (negated)
			o = o == EQ ? NE : o == NE ? EQ : o == LT ? GE :
			    o == GE ? LT : o == LE ? GT : LE;
		if (o == GT || o == GE) {
			t = l;
			l = r;
			r = t;
			o = o == GT ? LT : LE;
		}
		load_both(l, r);
		help("__hack_fcmp", 0);
		j = o == EQ ? JEQ : o == NE ? JNE : o == LT ? JLT : JLE;
		jump(negated ? 7 - j : j, target);
		return;
	}
	if (ISQUAD(l->n_type) || ISQUAD(r->n_type)) {
		l = quad(l);
		r = quad(r);
		if (ISCONST(r) && getlval(r) == 0 && (o == LT || o == GE ||
		    o == EQ || o == NE)) {
			t = words_of(l);
			al = mem(plus(t, 3), 0);
			for (n = 0; n < 3 && (o == EQ || o == NE); n++)
				al = node(OR, INT, al, mem(plus(t, n), 0));
			compare(o, al, con(0), target);
			return;
		}
		load_both(l, r);
		help(o >= ULE ? "__hack_cmpu64" : "__hack_cmps64", 0);
		o = o >= ULE ? o - (ULE - LE) : o;
		jump(o == EQ ? JEQ : o == NE ? JNE : o == LT ? JLT :
		    o == LE ? JLE : o == GT ? JGT : JGE, target);
		return;
	}
	/* long */
	if (ISCONST(r) && getlval(r) == 0 && (o == LT || o == GE)) {
		split(l, &al, &ah);
		compare(o, ah, con(0), target);
		return;
	}
	if (o == EQ || o == NE) {
		split(r, &bl, &bh);
		if (!pure(l, 0))
			settle(&bl, &bh);
		split(l, &al, &ah);
		if (ISCONST(r) && getlval(r) == 0) {
			settle(&al, &ah);
			compare(o, node(OR, INT, al, ah), con(0), target);
			return;
		}
		n = new_label();
		if (ISCONST(ah) && ISCONST(bh) && VALUE(ah) == VALUE(bh)) {
			compare(o, al, bl, target);
			return;
		}
		compare(NE, al, bl, o == NE ? target : n);
		compare(o, ah, bh, target);
		label(n);
		return;
	}
	long_helper(o >= ULE ? "__hack_cmpu32" : "__hack_cmps32", l, r, 1);
	o = o >= ULE ? o - (ULE - LE) : o;
	jump(o == LT ? JLT : o == LE ? JLE : o == GT ? JGT : JGE, target);
}

/* A switch: p->n_left is a temporary, the cases are in order. */
static void
choose(NODE *p)
{
	NODE *x = p->n_left, *q, *lo, *hi;
	NODE **v;
	int n = 0, i, k, other, d, range, c;
	struct ins *t;

	for (q = p->n_right; q->n_op == CM; q = q->n_left)
		n++;
	other = q->n_rval;		/* the default comes first */
	v = zalloc((n + 1) * sizeof *v);
	for (i = n, q = p->n_right; q->n_op == CM; q = q->n_left)
		v[--i] = q->n_right;
	if (ISQUAD(x->n_type)) {
		q = words_of(x);
		for (i = 0; i < n; i++) {
			int next = new_label();

			for (k = 0; k < 4; k++)
				compare(k < 3 ? NE : EQ, mem(plus(q, k), 0),
				    con((int)(getlval(v[i]) >> 16 * k)),
				    k < 3 ? next : (int)v[i]->n_rval);
			label(next);
		}
		jump(JMP, other);
		return;
	}
	if (!ISWORD(x->n_type)) {
		for (i = 0; i < n; i++) {
			int next = new_label();

			split(x, &lo, &hi);
			compare(NE, lo, con((int)getlval(v[i])), next);
			compare(EQ, hi, con((int)(getlval(v[i]) >> 16)),
			    v[i]->n_rval);
			label(next);
		}
		jump(JMP, other);
		return;
	}
	range = n ? (int)(getlval(v[n - 1]) - getlval(v[0])) : 0;
	if (n >= 7 && range < 3 * n && hack_opt) {
		int first = (int)(short)getlval(v[0]);

		t = NULL;
		binary(PLUS, x, con(-first), TO_D);
		c = new_cell();
		if (first)
			store(c);
		if (first || !nonneg(x))
			jump(JLT, other);
		load(O_CONST, range, NULL);
		op(TO_D, C_DSUBA);
		jump(JGT, other);
		if (first) {
			load(O_CELL, c, NULL);
			op(TO_D, C_A + C_MEM);
		} else
			gen(x, TO_D);
		t = add(I_TABLE);
		t->n = range + 1;
		t->table = zalloc(t->n * sizeof(int));
		t->back = new_label();
		for (i = 0; i < t->n; i++)
			t->table[i] = other;
		for (i = 0; i < n; i++)
			t->table[getlval(v[i]) - getlval(v[0])] = v[i]->n_rval;
		return;
	}
	gen(x, TO_D);
	d = 0;
	for (i = 0; i < n; i++) {
		k = (int)(short)(getlval(v[i]) - d);
		if (k == 1 || k == -1)
			op(TO_D, k == 1 ? C_DDEC : C_DINC);
		else if (k) {
			load(O_CONST, k > 0 ? k : -k & 0x7fff, NULL);
			op(TO_D, k > 0 ? C_DSUBA : C_DADDA);
			if (k == -32768)
				cerror("case value");
		}
		d = (int)getlval(v[i]);
		jump(JEQ, v[i]->n_rval);
	}
	jump(JMP, other);
}

static void
statement(NODE *p)
{
	NODE *lo, *hi, *l = p->n_left;
	TWORD t = p->n_type;

	switch (p->n_op) {
	case ICON: case NAME: case TEMP: case OREG:
		if (!ISVOL(p->n_qual))
			return;
		break;
	case ASSIGN:
		if (ISWORD(t)) {
			assign(l, p->n_right, 0);
			return;
		}
		break;
	case CBRANCH:
		branch_on(l, (int)getlval(p->n_right));
		return;
	case GOTO:
		if (l->n_op != ICON)
			cerror("computed goto");
		jump(JMP, (int)getlval(l));
		return;
	case FORCE:
		if (words(t) == 2) {
			split(l, &lo, &hi);
			if (helped(hi))
				settle(&lo, &hi);
			assign(cell(13), lo, 0);
			assign(cell(9), hi, 0);
		} else
			assign(cell(13), l, 0);
		return;
	case CALL: case UCALL:
		if (!INMEMORY(t)) {
			if (strcmp(l->n_name, "__va_start"))
				call(p, NULL);
			return;
		}
		break;
	case SWITCH:
		choose(p);
		return;
	case UMUL:
		if (t == STRTY || t == UNIONTY) {
			statement(l);
			return;
		}
		break;
	case XASM:
		uerror("asm with operands is not supported");
		return;
	}
	if (p->n_op == SCONV && t == VOID) {
		statement(l);
		return;
	}
	if (INMEMORY(t))
		location(p);
	else if (words(t) == 2) {
		split(p, &lo, &hi);
		if (!pure(lo, 0))
			gen(lo, TO_D);
		if (!pure(hi, 0))
			gen(hi, TO_D);
	} else
		gen(p, TO_D);
}

/* What is known about the temporaries */

static void
count(NODE *p, int assigned)
{
	struct temp *t;

	switch (p->n_op) {
	case TEMP:
		t = temp(p);
		if (assigned)
			t->defs++;
		else
			t->uses++;
		if (INMEMORY(p->n_type) && t->place < 0) {
			t->place = frame_size;
			frame_size += 4;
		}
		return;
	case ADDROF:
		if (p->n_left->n_op == TEMP) {
			t = temp(p->n_left);
			t->uses += 2;
			t->defs += 2;
			if (t->place < 0) {
				t->place = frame_size;
				frame_size += words(p->n_left->n_type);
			}
			return;
		}
		break;
	case ASSIGN:
		count(p->n_left, 1);
		count(p->n_right, 0);
		return;
	}
	if (optype(p->n_op) != LTYPE)
		count(p->n_left, 0);
	if (optype(p->n_op) == BITYPE)
		count(p->n_right, 0);
}

static int changed;

static void
find_nonneg(NODE *p)
{
	struct temp *t;

	if (p->n_op == ASSIGN && p->n_left->n_op == TEMP) {
		t = temp(p->n_left);
		if (t->nonneg && !(ISWORD(p->n_left->n_type) &&
		    nonneg(p->n_right))) {
			t->nonneg = 0;
			changed = 1;
		}
	}
	if (optype(p->n_op) != LTYPE)
		find_nonneg(p->n_left);
	if (optype(p->n_op) == BITYPE)
		find_nonneg(p->n_right);
}

/*
 * Put the value of a temporary that is used once where it is used, if nothing
 * changes it on the way: `t = i; i = i + 1; a[t] = 0`, for which a[i - 1] will
 * do.
 */
static NODE **
find_use(NODE **pp, int t)
{
	NODE *p = *pp, **q;

	if (p->n_op == TEMP && p->n_rval == t)
		return pp;
	if (optype(p->n_op) != LTYPE && (q = find_use(&p->n_left, t)))
		return q;
	if (optype(p->n_op) == BITYPE)
		return find_use(&p->n_right, t);
	return NULL;
}

/* Does p, apart from its root, assign to a temporary in e or, if e reads
 * memory, to memory? */
static int
disturbs(NODE *p, NODE *e, int root)
{
	int o = p->n_op;

	if (o == STASG || (dope[o] & CALLFLG) || o == XASM)
		if (!pure(e, 1))
			return 1;
	if (o == ASSIGN && !root) {
		if (p->n_left->n_op == TEMP ? find_use(&e,
		    p->n_left->n_rval) != NULL : !pure(e, 1))
			return 1;
	}
	return (optype(o) != LTYPE && disturbs(p->n_left, e, 0)) ||
	    (optype(o) == BITYPE && disturbs(p->n_right, e, 0));
}

static int
size(NODE *p)
{
	return 1 + (optype(p->n_op) != LTYPE ? size(p->n_left) : 0) +
	    (optype(p->n_op) == BITYPE ? size(p->n_right) : 0);
}

static void
forward(void)
{
	int i, j, t, d;
	NODE *p, *e, *q, **use;

	for (i = nstmts - 1; i >= 0; i--) {
		if (stmts[i]->type != IP_NODE)
			continue;
		p = stmts[i]->ip_node;
		if (p->n_op != ASSIGN || p->n_left->n_op != TEMP)
			continue;
		t = p->n_left->n_rval;
		e = p->n_right;
		if (temp(p->n_left)->defs != 1 || temp(p->n_left)->uses != 1 ||
		    p->n_left->n_type == STRTY || !pure(e, 0) || size(e) > 40 ||
		    (!ISWORD(p->n_type) && e->n_op != TEMP && e->n_op != ICON))
			continue;
		d = 0;
		for (j = i + 1; j < nstmts; j++) {
			if (stmts[j]->type != IP_NODE)
				break;
			q = stmts[j]->ip_node;
			use = find_use(&stmts[j]->ip_node, t);
			if (use && *use == q)
				break;
			if (use) {
				if (disturbs(q, e, 1))
					break;
				if (ISWORD(p->n_type)) {
					TWORD ty = (*use)->n_type;

					if (d)
						e = tidy(node(PLUS, e->n_type,
						    e, con(-d)));
					*use = tidy(node(SCONV, ty, e, NULL));
				} else
					*use = e;
				stmts[j]->ip_node = tidy(q);
				/* a note for function() */
				q = p->n_left;
				stmts[i]->ip_node = con(0);
				stmts[i]->ip_node->n_name = "$";
				stmts[i]->ip_node->n_left = q;
				stmts[i]->ip_node->n_right = p->n_right;
				break;
			}
			/* v = v + d, for e = v */
			if (e->n_op == TEMP && ISWORD(e->n_type) &&
			    q->n_op == ASSIGN && same(q->n_left, e) &&
			    q->n_right->n_op == PLUS &&
			    same(q->n_right->n_left, e) &&
			    ISCONST(q->n_right->n_right)) {
				d += VALUE(q->n_right->n_right);
				if (abs(d) > 3)
					break;
				continue;
			}
			if (disturbs(q, e, 0) || q->n_op == CBRANCH ||
			    q->n_op == GOTO || q->n_op == SWITCH)
				break;
		}
	}
}

/* All of one function has arrived. */
static void
function(struct interpass_prolog *pro, struct interpass_prolog *epi)
{
	int i, line = -1;

	code.next = code.prev = &code;
	ncells = FIRST_CELL;
	labels = epi->ip_lblnum + 1;
	frame_size = epi->ipp_autos;
	temp_base = pro->ip_tmpnum;
	ntemps = epi->ip_tmpnum - temp_base + 1;
	temps = zalloc((ntemps + 1) * sizeof *temps);
	for (i = 0; i < ntemps; i++) {
		temps[i].cell[0] = new_cell();
		temps[i].cell[1] = new_cell();
		temps[i].place = -1;
		temps[i].nonneg = 1;
	}
	for (i = 0; i < nstmts; i++)
		if (stmts[i]->type == IP_NODE) {
			/* These trees are ours: they are not freed there. */
			NODE *p = copy(stmts[i]->ip_node);

			tfree(stmts[i]->ip_node);
			stmts[i]->ip_node = tidy(p);
		}
	for (i = 0; i < nstmts; i++)
		if (stmts[i]->type == IP_NODE)
			count(stmts[i]->ip_node, 0);
	/* bfcode() clears one in case there are arrays of variable size. */
	for (i = 0; i < nstmts; i++) {
		NODE *p = stmts[i]->ip_node;

		if (stmts[i]->type == IP_NODE && p->n_op == ASSIGN &&
		    p->n_left->n_op == TEMP && ISCONST(p->n_right) &&
		    temp(p->n_left)->uses == 0 && temp(p->n_left)->defs == 1 &&
		    ISWORD(p->n_type) && variable(p->n_left) == 0)
			stmts[i]->ip_node = con(0);
	}
	if (hack_opt)
		forward();
	for (i = 0; hack_debug && i < nstmts; i++)
		if (stmts[i]->type == IP_NODE)
			fwalk(stmts[i]->ip_node, e2print, 0);
		else
			fprintf(stderr, "L%d:\n", stmts[i]->ip_lbl);
	do {
		changed = 0;
		for (i = 0; i < nstmts; i++)
			if (stmts[i]->type == IP_NODE)
				find_nonneg(stmts[i]->ip_node);
	} while (changed);
	for (i = 0; i < ntemps; i++)
		if (temps[i].defs == 0 || temps[i].place >= 0)
			temps[i].nonneg = 0;

	for (i = 0; i < nstmts; i++) {
		struct interpass *ip = stmts[i];

		lineno = ip->lineno;
		switch (ip->type) {
		case IP_NODE:
			if (ip->ip_node->n_op == ICON) {
				if (strcmp(ip->ip_node->n_name, "$") == 0)
					assigned(code.prev, ip->ip_node->n_left,
					    ip->ip_node->n_right);
				break;
			}
			if (ip->lineno != line)
				add(I_LOC)->op.val = line = ip->lineno;
			statement(ip->ip_node);
			break;
		case IP_DEFLAB:
			label(ip->ip_lbl);
			line = -1;
			break;
		case IP_ASM:
			if (ip->ip_asm[0])
				uerror("asm is not supported");
			break;
		}
	}
	add(I_RET)->uses = (words(DECREF(pro->ipp_type)) == 2 ? 1 << 9 : 0) |
	    (DECREF(pro->ipp_type) == VOID ? 0 : 1 << 13);
	if (nerrors)
		return;
	optimize(0);
	allocate();
	optimize(1);
	emit_function(epi);
}

void
pass2_compile(struct interpass *ip)
{
	static struct interpass *pro;

	if (ip->type == IP_PROLOG) {
		pro = ip;
		nstmts = 0;
		return;
	}
	if (ip->type != IP_EPILOG) {
		if (nstmts == maxstmts) {
			maxstmts = maxstmts * 2 + 100;
			stmts = realloc(stmts, maxstmts * sizeof *stmts);
		}
		stmts[nstmts++] = ip;
		return;
	}
	function((struct interpass_prolog *)pro, (struct interpass_prolog *)ip);
	while (nstmts)
		free(stmts[--nstmts]);
	free(pro);
	free(ip);
	free_all();
}

/* Options for the code generator: -mO0, -mO1, -mOs, -md */
void
mflags(char *s)
{
	if (*s == 'O')
		hack_opt = s[1] == 's' ? 2 : s[1] != '0';
	else if (*s == 'd')
		hack_debug = 1;
}

/* For the debugging output of the front end, and -md */
void
e2print(NODE *p, int down, int *a, int *b)
{
	fprintf(stderr, "%*s%s %d %lld %s type %x\n", down * 2, "",
	    opst[p->n_op], optype(p->n_op) == BITYPE ? 0 : p->n_rval,
	    optype(p->n_op) == LTYPE ? getlval(p) : 0,
	    p->n_name ? p->n_name : "", p->n_type);
	*a = *b = down + 1;
}
