/*
 * The front end hands over to the Hack code generator here. This replaces the
 * pass2.h of PCC, whose second pass is not used.
 */
#ifndef HACK_PASS2_H
#define HACK_PASS2_H

#include "manifest.h"

extern int dope[];
extern char *opst[];
#define OPTYPE(x)	(dope[x] & TYFLG)
#define optype(o)	(dope[o] & TYFLG)
#define CONSZ_WORD(v)	((int)(short)(v))

enum { ATTR_P2STRUCT = ATTR_MI_MAX + 100 };	/* see p2tree() */

extern int hack_opt;		/* 0: none, 1: normal, 2: for size */
extern int hack_debug;
extern int hack_last_param;
#define MAX_MOVED	256
extern char hack_param_moved[];	/* [-place]: it is in a temporary */	/* frame position of the last parameter */

NODE *talloc(void);

#endif
