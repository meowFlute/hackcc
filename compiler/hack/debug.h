/* Variables of the current function, for the debugger: debug.c, where.c */
struct symtab;
struct variable {
	struct symtab *sp;	/* while it is in scope */
	char *name, *type;
	char *symbol;		/* static: its data */
	int temp;		/* temporary of the front end, or -1 */
	int place;		/* else: place in the frame. Parameter: at entry */
	int param;
	int first, last;	/* lines from which it is visible */
};
extern struct variable *variables;
extern int nvariables;
extern int function_line;	/* of its `{` */

/* What the code generator keeps of the function that was parsed last. That of an
 * inline function waits until it is known whether the function is needed. */
struct function {
	struct variable *variables;
	int nvariables, nfinished, maxvariables;
	int line, last_param;
	char param_moved[MAX_MOVED];
};
void exchange_function(struct function *);

void debug_data(struct symtab *, char *symbol);
void debug_parameter(struct symtab *, int place);
void debug_return_type(char *name);
char *data_symbol(struct symtab *);
