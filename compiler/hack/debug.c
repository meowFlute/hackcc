/*
 * What a debugger needs to know about variables and types. The front end calls
 * the stabs_*() functions here as it reads declarations; where.c then finds out
 * where each variable is. Directives:
 *
 *	.ftype function type			what it returns
 *	.gvar symbol type
 *	.lvar number type name [symbol]		variable of a function; symbol:
 *						it is static
 *	.lv number state			where it is from here on
 *	.struct id words s|u tag
 *	.member id offset type bits bit-offset name
 *
 * Types: c C i I l L f d v as char, unsigned char, int, unsigned, long,
 * unsigned long, float, double and void; *T pointer, [n]T array, {id} struct or
 * union, F function.
 */
#include "pass1.h"
#include "pass2.h"
#include "debug.h"
#undef n_type
#define n_type ptype
#undef n_ap

struct variable *variables;
int nvariables;

static int maxvariables, nfinished;

/* Structs and unions that some type has mentioned */
static struct sou {
	struct ssdesc *ss;
	char *tag;
	int is_union, done;
} *sous;
static int nsous, maxsous;

static int
sou_number(struct ssdesc *ss, int is_union)
{
	int i;

	for (i = 0; i < nsous; i++)
		if (sous[i].ss == ss)
			break;
	if (i == nsous) {
		if (nsous == maxsous) {
			maxsous = maxsous * 2 + 50;
			sous = realloc(sous, maxsous * sizeof *sous);
		}
		memset(&sous[nsous], 0, sizeof *sous);
		sous[nsous++].ss = ss;
	}
	if (is_union >= 0)
		sous[i].is_union = is_union;
	return i;
}

static char *
type_name(char *s, char *end, TWORD t, union dimfun *df, struct ssdesc *ss)
{
	for (; ISPTR(t) || ISARY(t) || ISFTN(t); t = DECREF(t)) {
		if (end - s < 40)
			break;			/* too deep to be useful */
		if (ISPTR(t))
			*s++ = '*';
		else if (ISARY(t)) {
			s += sprintf(s, "[%d]", df->ddim == NOOFFSET ||
			    df->ddim < 0 ? 0 : df->ddim);
			df++;
		} else {
			*s++ = 'F';
			*s = 0;
			return s;
		}
	}
	switch (t) {
	case CHAR: *s++ = 'c'; break;
	case UCHAR: *s++ = 'C'; break;
	case UNSIGNED: case USHORT: case BOOL: *s++ = 'I'; break;
	case LONG: *s++ = 'l'; break;
	case ULONG: *s++ = 'L'; break;
	case LONGLONG: *s++ = 'q'; break;
	case ULONGLONG: *s++ = 'Q'; break;
	case FLOAT: *s++ = 'f'; break;
	case DOUBLE: case LDOUBLE: *s++ = 'd'; break;
	case STRTY:
	case UNIONTY:
		if (ss != NULL) {
			s += sprintf(s, "{%d}", sou_number(ss, t == UNIONTY));
			break;
		}
		/* FALLTHROUGH */
	case VOID: *s++ = 'v'; break;
	default: *s++ = 'i'; break;		/* also enums */
	}
	*s = 0;
	return s;
}

static char *
type_of(TWORD t, union dimfun *df, struct ssdesc *ss)
{
	static char buf[160];

	type_name(buf, buf + sizeof buf, t, df, ss);
	return buf;
}

/* Print the structs that are complete by now. */
static void
print_structs(void)
{
	struct symtab *sp;
	struct ssdesc *ss;
	int i, bits;

	for (i = 0; i < nsous; i++) {
		ss = sous[i].ss;
		if (sous[i].done || ss->sz <= 0)
			continue;
		sous[i].done = 1;
		printf(".struct %d %d %c %s\n", i, ss->sz / SZCHAR,
		    sous[i].is_union ? 'u' : 's',
		    sous[i].tag ? sous[i].tag : "-");
		for (sp = ss->sp; sp != NULL; sp = sp->snext) {
			if (sp->sname == NULL)
				continue;
			bits = sp->sclass & FIELD ? sp->sclass & FLDSIZ : 0;
			printf(".member %d %d %s %d %d %s\n", i,
			    sp->soffset / SZCHAR,
			    type_of(sp->stype, sp->sdf, sp->sss), bits,
			    bits ? sp->soffset % SZCHAR : 0, sp->sname);
		}
	}
}

void
stabs_struct(struct symtab *sp)
{
	int n;

	if (sp != NULL && sp->sss != NULL && sp->sname != NULL) {
		n = sou_number(sp->sss, -1);	/* may move sous[] */
		sous[n].tag = sp->sname;
	}
}

/* Static data: called where it is defined. */
void
debug_data(struct symtab *sp, char *symbol)
{
	if (gflag && sp->slevel == 0 && sp->sname != NULL &&
	    (sp->sflags & SMASK) == SNORMAL)
		printf(".gvar %s %s\n", symbol,
		    type_of(sp->stype, sp->sdf, sp->sss));
}

void
debug_return_type(char *name)
{
	TWORD t = cftnsp->stype;

	if (gflag)
		printf(".ftype %s %s\n", name, type_of(DECREF(t),
		    cftnsp->sdf + 1, cftnsp->sss));
}

int function_line;

/* A function starts: the parser is at its `{`. */
void
stabs_func(struct symtab *sp)
{
	int i;

	function_line = stmtline = lineno;
	for (i = 0; i < nvariables; i++) {
		free(variables[i].type);
		free(variables[i].symbol);
	}
	nvariables = nfinished = 0;
}

/* Exchange what is known of the current function with *f. */
void
exchange_function(struct function *f)
{
	struct function old;

	old.variables = variables;
	old.nvariables = nvariables;
	old.nfinished = nfinished;
	old.maxvariables = maxvariables;
	old.line = function_line;
	old.last_param = hack_last_param;
	memcpy(old.param_moved, hack_param_moved, MAX_MOVED);
	variables = f->variables;
	nvariables = f->nvariables;
	nfinished = f->nfinished;
	maxvariables = f->maxvariables;
	function_line = f->line;
	hack_last_param = f->last_param;
	memcpy(hack_param_moved, f->param_moved, MAX_MOVED);
	*f = old;
}

static struct variable *
variable_of(struct symtab *sp)
{
	int i;

	for (i = nfinished; i < nvariables; i++)
		if (variables[i].sp == sp)
			return &variables[i];
	return NULL;
}

void
stabs_newsym(struct symtab *sp)
{
	struct variable *v;

	/* Parameters come from dclargs(), after stabs_func(). */
	if (blevel < 1 || sp->slevel < 1 || sp->sname == NULL ||
	    (sp->sflags & SMASK) != SNORMAL || (ISFTN(sp->stype)) ||
	    (sp->sclass != AUTO && sp->sclass != REGISTER &&
	    sp->sclass != STATIC && sp->sclass != PARAM) || variable_of(sp))
		return;
	if (sp->sclass == PARAM && blevel > 1)
		return;				/* of a prototype */
	if (nvariables == maxvariables) {
		maxvariables = maxvariables * 2 + 50;
		variables = realloc(variables, maxvariables * sizeof *v);
	}
	v = &variables[nvariables++];
	memset(v, 0, sizeof *v);
	v->sp = sp;
	v->name = sp->sname;
	v->first = sp->sclass == PARAM ? 0 : stmtline;
	v->last = 0x7fffffff;
	v->temp = -1;
}

/* The stack slot of a parameter, before it is copied to a temporary */
void
debug_parameter(struct symtab *sp, int place)
{
	struct variable *v = variable_of(sp);

	if (v != NULL) {
		v->param = 1;
		v->place = place;
	}
}

/* A block ends: its symbols are about to go. */
void
stabs_rbrac(int level)
{
	struct variable *v;
	struct symtab *sp;
	int i;

	for (i = nfinished; i < nvariables; i++) {
		v = &variables[i];
		sp = v->sp;
		if (sp == NULL || (sp->slevel < level && level > 2))
			continue;
		if (level > 2)
			v->last = lineno;
		/* An array of variable size is known by the address of its
		 * first element. */
		v->type = strdup(sp->sflags & SDYNARRAY ?
		    type_of(INCREF(DECREF(DECREF(sp->stype))), sp->sdf + 1,
		    sp->sss) : type_of(sp->stype, sp->sdf, sp->sss));
		if (sp->sclass == STATIC)
			v->symbol = strdup(data_symbol(sp));
		else if (sp->sflags & STNODE)
			v->temp = sp->soffset;
		else
			v->place = sp->soffset / SZINT;
		v->sp = NULL;
	}
	while (nfinished < nvariables && variables[nfinished].sp == NULL)
		nfinished++;
	print_structs();
}

void
stabs_efile(char *name)
{
	int n;

	do {
		n = nsous;
		print_structs();
	} while (n != nsous);
}

void stabs_init(void) { }
void stabs_file(char *name) { }
void stabs_line(int line) { }
void stabs_lbrac(int level) { }
void stabs_chgsym(struct symtab *sp) { }
