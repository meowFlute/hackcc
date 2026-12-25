/*
 * The part of the front end that depends on the target: declarations, data and
 * the fixing of expression trees before the code generator gets them.
 */
#include "pass1.h"
#include "pass2.h"
#include "unicode.h"
#include "debug.h"
#undef n_type
#define n_type ptype
#undef n_ap

int hack_last_param;
char hack_param_moved[MAX_MOVED];

/*
 * Data: `.var name words scope`, then `.init` and `.reloc` for what is not 0.
 */
static char data_name[300];
static int data_at;			/* the next word */
static unsigned bits;			/* bit-fields of that word */
static int nbits;

char *
data_symbol(struct symtab *sp)
{
	static char buf[300];

	if (sp->slevel == 0)
		return getexname(sp);
	if (sp->sname != NULL && (sp->sflags & SMASK) != SSTRING)
		snprintf(buf, sizeof buf, "%s.%d", exname(sp->sname),
		    abs(sp->soffset));
	else
		snprintf(buf, sizeof buf, LABFMT, abs(sp->soffset));
	return buf;
}

static void
flush_bits(void)
{
	if (nbits == 0)
		return;
	if (bits)
		printf(".init %s %d %u\n", data_name, data_at, bits & 0xffff);
	bits = nbits = 0;
	data_at++;
}

static void
word(int value)
{
	flush_bits();
	if (value & 0xffff)
		printf(".init %s %d %u\n", data_name, data_at, value & 0xffff);
	data_at++;
}

static void
declare_data(struct symtab *sp, int words)
{
	flush_bits();
	snprintf(data_name, sizeof data_name, "%s", data_symbol(sp));
	data_at = 0;
	printf(".var %s %d %s\n", data_name, words > 0 ? words : 1,
	    sp->slevel || sp->sclass == STATIC || sp->sclass == USTATIC ?
	    "static" : "global");
	debug_data(sp, data_name);
}

void
defloc(struct symtab *sp)
{
	if (ISFTN(sp->stype))
		return;
	declare_data(sp, tsize(sp->stype, sp->sdf, sp->sss) / SZCHAR);
}

void
defzero(struct symtab *sp)
{
	defloc(sp);
}

void setseg(int seg, char *name) { }
void defalign(int al) { }

void
infld(CONSZ off, int fsz, CONSZ val)
{
	int n;

	for (; fsz > 0; fsz -= n, val >>= n) {	/* a part for each word */
		n = SZINT - nbits < fsz ? SZINT - nbits : fsz;
		bits |= (unsigned)(val & SZMASK(n)) << nbits;
		nbits += n;
		if (nbits == SZINT)
			flush_bits();
	}
}

void
zbits(OFFSZ off, int fsz)
{
	if (nbits) {
		int n = SZINT - nbits < fsz ? SZINT - nbits : fsz;

		nbits += n;
		fsz -= n;
		if (nbits == SZINT)
			flush_bits();
	}
	data_at += fsz / SZINT;
	nbits += fsz % SZINT;
}

int
ninval(CONSZ off, int fsz, P1ND *p)
{
	TWORD t = p->n_type;
	int i, n;

	if (p->n_op == FCON) {
		uint32_t *words = soft_toush(p->n_scon, t, &n);

		for (i = 0; i < (t == FLOAT ? 2 : 4); i++)
			word(words[i / 2] >> i % 2 * 16);
		return 1;
	}
	if (p->n_op != ICON)
		cerror("initializer");
	if (p->n_sp != NULL) {
		flush_bits();
		printf(".reloc %s %d %s %d\n", data_name, data_at,
		    data_symbol(p->n_sp),
		    (int)glval(p) + (ISFTN(p->n_sp->stype) != 0));
		data_at++;
		fsz -= SZINT;
		while ((fsz -= SZINT) >= 0)
			word(0);
		return 1;
	}
	for (i = 0; i < fsz; i += SZINT)
		word(glval(p) >> i);
	return 1;
}

void
instring(struct symtab *sp)
{
	char *s = sp->sname;
	int wide = BTYPE(sp->stype) == WCHAR_TYPE;

	defloc(sp);
	while (*s != 0) {
		if (wide)
			word((int)u82cp(&s));
		else if (*s == '\\')
			word(esccon(&s));
		else
			word((unsigned char)*s++);
	}
	word(0);
}

/* The assembler has names of its own. */
char *
exname(char *p)
{
	static char *taken[] = { "SP", "LCL", "ARG", "THIS", "THAT", "SCREEN",
	    "KBD", NULL };
	static char text[300];
	char *end;
	int i;

	if (p == NULL)
		return "";
	if (strcmp(p, "__hack_sp") == 0)
		return "SP";
	for (i = 0; taken[i] && strcmp(p, taken[i]); i++)
		;
	if (taken[i] == NULL && *p == 'R' && p[1] >= '0' && p[1] <= '9' &&
	    (p[1] != '0' || p[2] == 0) && strtol(p + 1, &end, 10) < 16 &&
	    *end == 0)
		i = 0;
	snprintf(text, sizeof text, "%s%s", p, taken[i] ? "$" : "");
	return text;
}

/* Types that are the same for the code; also char stays apart from int. */
TWORD
ctype(TWORD type)
{
	switch (BTYPE(type)) {
	case SHORT: MODTYPE(type, INT); break;
	case USHORT: MODTYPE(type, UNSIGNED); break;
	case LDOUBLE: MODTYPE(type, DOUBLE); break;
	}
	return type;
}

static int
one_word(TWORD t)
{
	return t < LONG || t > BTMASK;
}

P1ND *
clocal(P1ND *p)
{
	struct symtab *q;
	P1ND *r, *l;

	switch (p->n_op) {
	case NAME:
		if ((q = p->n_sp) == NULL)
			break;
		if (q->sclass == PARAM || q->sclass == AUTO) {
			r = block(REG, NULL, NULL, PTR+STRTY, 0, 0);
			slval(r, 0);
			r->n_rval = FPREG;
			p = stref(block(STREF, r, p, 0, 0, 0));
		} else if (q->sclass == STATIC && q->slevel > 0)
			slval(p, 0);
		break;

	case PCONV:
	case SCONV:
		l = p->n_left;
		if (l->n_op == COMOP || p->n_type == VOID)
			break;
		if (p->n_type == l->n_type)
			return p1nfree(p);
		if (l->n_op == ICON) {
			if (l->n_sp == NULL) {
				if (ISPTR(l->n_type))
					l->n_type = UNSIGNED;
				if (ISPTR(p->n_type)) {
					concast(l, UNSIGNED);
					l->n_type = p->n_type;
				} else if (!concast(l, p->n_type))
					break;
			} else if (one_word(p->n_type))
				l->n_type = p->n_type;
			else
				break;
			l->pss = p->pss;
			l->pdf = p->pdf;
			return p1nfree(p);
		}
		break;

	case FORCE:
		/* bfcode() made such results go through the hidden pointer. */
		if (p->n_type == STRTY || p->n_type == UNIONTY ||
		    p->n_type == DOUBLE || p->n_type == LONGLONG ||
		    p->n_type == ULONGLONG) {
			p1tfree(p);
			p = bcon(0);
		}
		break;
	}
	return p;
}

/* Floating-point constants live in memory. */
void
myp2tree(P1ND *p)
{
	struct symtab *sp;

	if (p->n_op != FCON)
		return;
	sp = permalloc(sizeof *sp);
	memset(sp, 0, sizeof *sp);
	sp->sclass = STATIC;
	sp->slevel = 1;
	sp->soffset = getlab();
	sp->stype = p->n_type;
	defloc(sp);
	ninval(0, tsize(sp->stype, sp->sdf, sp->sss), p);
	p->n_op = NAME;
	slval(p, 0);
	p->n_sp = sp;
}

int andable(P1ND *p) { return 1; }

/* What may be a temporary; the code generator decides where it lives. */
int
cisreg(TWORD t)
{
	return t != DOUBLE && t != LDOUBLE && t != LONGLONG && t != ULONGLONG;
}

/*
 * Arrays of variable size are on the heap. __hack_vla(last, keep, n) in the
 * runtime makes one: `last` is the newest one that this call of the function
 * has. Those newer than `keep`, the innermost one that is still in scope, are
 * freed first: so it does not matter how their blocks were left.
 */
static int newest;		/* a temporary: the address of that array */
static int has_arrays;
static struct { int temp, level, outer; } arrays[100];
static int narrays, inner;	/* from 1; the innermost one in scope, or 0 */

/* The labels and gotos of the function, and the array they are in the scope of */
static struct { struct symtab *label; int scope, line, is_goto; } *jumps;
static int njumps, maxjumps;

int array_scope(void) { return inner; }

/* Control may leave the scope of an array, but only enter by its declaration. */
void
check_jump(int from, int to)
{
	while (from && from != to)
		from = arrays[from].outer;
	if (from != to)
		uerror("jump into the scope of an array of variable size");
}

static void
add_jump(struct symtab *label, int is_goto)
{
	if (njumps == maxjumps)
		jumps = xrealloc(jumps, (maxjumps += 50) * sizeof *jumps);
	jumps[njumps].label = label;
	jumps[njumps].scope = inner;
	jumps[njumps].line = lineno;
	jumps[njumps++].is_goto = is_goto;
}

void array_label(struct symtab *sp) { add_jump(sp, 0); }
void array_goto(struct symtab *sp) { add_jump(sp, 1); }

static void
check_jumps(void)
{
	int i, j, line = lineno;

	for (i = 0; has_arrays && i < njumps; i++)
		for (j = 0; jumps[i].is_goto && j < njumps; j++)
			if (!jumps[j].is_goto &&
			    jumps[j].label == jumps[i].label) {
				lineno = jumps[i].line;
				check_jump(jumps[i].scope, jumps[j].scope);
			}
	lineno = line;
	njumps = 0;
}

static P1ND *
array_call(P1ND *keep, P1ND *n)
{
	static struct symtab *sp;
	P1ND *a;

	if (sp == NULL) {
		sp = permalloc(sizeof *sp);
		memset(sp, 0, sizeof *sp);
		sp->sname = "__hack_vla";
		sp->sclass = EXTERN;
		sp->stype = INCREF(INT) == (PTR|INT) ?
		    (PTR << TSHIFT) + FTN + INT : 0;
		sp->sdf = permalloc(sizeof *sp->sdf);
		memset(sp->sdf, 0, sizeof *sp->sdf);
	}
	a = block(CM, tempnode(newest, PTR|INT, 0, 0), keep, INT, 0, 0);
	a = block(CM, a, n, INT, 0, 0);
	return buildtree(CALL, nametree(sp), a);
}

/* Make the array whose address is t, with p objects of `size` bits. */
void
spalloc(P1ND *t, P1ND *p, OFFSZ size)
{
	int temp = regno(t);
	P1ND *keep;

	end_of_scope(blevel);
	keep = inner ? tempnode(arrays[inner].temp, PTR|INT, 0, 0) : bcon(0);
	if (narrays == 99)
		uerror("too many arrays of variable size");
	else {
		arrays[++narrays].temp = temp;
		arrays[narrays].level = blevel;
		arrays[narrays].outer = inner;
		inner = narrays;
	}
	has_arrays = 1;
	inline_never();
	p = buildtree(MUL, p, xbcon(size / SZCHAR, NULL, UNSIGNED));
	ecomp(buildtree(ASSIGN, tempnode(newest, PTR|INT, 0, 0),
	    array_call(keep, p)));
	ecomp(buildtree(ASSIGN, t, makety(tempnode(newest, PTR|INT, 0, 0),
	    t->n_td)));
}

/* A block ended: later ones at its level cannot see its arrays. */
void
end_of_scope(int level)
{
	while (inner && arrays[inner].level > level)
		inner = arrays[inner].outer;
}

static int
hidden_result(TWORD t)
{
	return t == STRTY || t == UNIONTY || t == DOUBLE || t == LONGLONG ||
	    t == ULONGLONG;
}

void
bfcode(struct symtab **sp, int cnt)
{
	extern P1ND *cftnod;
	TWORD t = DECREF(cftnsp->stype);
	int i, at, words, hidden = hidden_result(t);
	P1ND *n, *r;

	hack_last_param = -1;
	memset(hack_param_moved, 0, sizeof hack_param_moved);
	for (i = 0; i < cnt; i++) {
		if (hidden)
			sp[i]->soffset -= SZINT;
		hack_last_param = sp[i]->soffset / SZINT;
		debug_parameter(sp[i], hack_last_param);
	}
	if (hidden) {
		r = block(REG, NULL, NULL, INCREF(INCREF(t)), cftnsp->sdf,
		    cftnsp->sss);
		slval(r, 0);
		r->n_rval = FPREG;
		r = block(PLUS, r, bcon(-2), r->n_type, r->pdf, r->pss);
		r = block(UMUL, r, NULL, INCREF(t), r->pdf, r->pss);
		n = tempnode(0, INCREF(t), cftnsp->sdf, cftnsp->sss);
		ecomp(block(ASSIGN, p1tcopy(n), r, n->n_type, n->pdf, n->pss));
		n = block(UMUL, n, NULL, t, cftnsp->sdf, cftnsp->sss);
		cftnod = tmpalloc(sizeof *cftnod);
		*cftnod = *n;
		/* The front end copies this tree; its nodes are not freed. */
		cftnod->n_left = tmpalloc(sizeof *cftnod);
		*cftnod->n_left = *n->n_left;
		p1tfree(n);
	}
	n = tempnode(0, PTR|INT, 0, 0);
	newest = regno(n);
	has_arrays = narrays = inner = njumps = 0;
	ecomp(buildtree(ASSIGN, n, bcon(0)));
	if (xtemps == 0)
		return;
	for (i = 0; i < cnt; i++) {
		if (ISSOU(sp[i]->stype) || cisreg(sp[i]->stype) == 0 ||
		    (cqual(sp[i]->stype, sp[i]->squal) & VOL))
			continue;
		at = -(sp[i]->soffset / SZINT);
		words = tsize(sp[i]->stype, sp[i]->sdf, sp[i]->sss) / SZINT;
		while (--words >= 0)
			if (at - words >= 0 && at < MAX_MOVED)
				hack_param_moved[at - words] = 1;
		n = tempnode(0, sp[i]->stype, sp[i]->sdf, sp[i]->sss);
		r = nametree(sp[i]);
		n = block(ASSIGN, n, r, n->n_type, n->pdf, n->pss);
		sp[i]->soffset = regno(n->n_left);
		sp[i]->sflags |= STNODE;
		ecomp(n);
	}
}

/* The function ends; its result is not in registers yet. */
void
efcode(void)
{
	check_jumps();
	if (has_arrays)
		ecomp(array_call(bcon(0), bcon(0)));
}
void bjobcode(void) { }
void ejobcode(int flag) { flush_bits(); }

/* Mark the arguments. */
P1ND *
funcode(P1ND *p)
{
	P1ND *r, *l;

	for (r = p->n_right; r->n_op == CM; r = r->n_left)
		if (r->n_right->n_op != STARG)
			r->n_right = block(FUNARG, r->n_right, NULL,
			    r->n_right->n_type, r->n_right->pdf,
			    r->n_right->pss);
	if (r->n_op != STARG) {
		l = p1alloc();
		*l = *r;
		r->n_op = FUNARG;
		r->n_left = l;
		r->n_type = l->n_type;
	}
	return p;
}

void fldty(struct symtab *p) { }

int
mygenswitch(int num, TWORD type, struct swents **p, int n)
{
	return SW_PASS2;
}

P1ND *
builtin_cfa(const struct bitable *bt, P1ND *a)
{
	uerror("%s is not supported", bt->name);
	return bcon(0);
}

P1ND *
builtin_return_address(const struct bitable *bt, P1ND *a)
{
	return builtin_cfa(bt, a);
}

P1ND *
builtin_frame_address(const struct bitable *bt, P1ND *a)
{
	return builtin_cfa(bt, a);
}

void calldec(P1ND *p, P1ND *q) { }
void extdec(struct symtab *q) { }
int mypragma(char *str) { return 0; }
void fixdef(struct symtab *sp) { }
void pass1_lastchance(struct interpass *ip) { }
