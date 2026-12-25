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

void debug_data(struct symtab *, char *symbol);
void debug_parameter(struct symtab *, int place);
void debug_return_type(char *name);
char *data_symbol(struct symtab *);
