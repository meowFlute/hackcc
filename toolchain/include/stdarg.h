#ifndef __HACK_STDARG_H
#define __HACK_STDARG_H

typedef char *va_list;

char *__va_start(void);

#define va_start(ap, last) ((ap) = __va_start())
#define va_arg(ap, type) (*(type *)((ap) -= sizeof(type)))
#define va_end(ap) ((void)((ap) = 0))

#endif
