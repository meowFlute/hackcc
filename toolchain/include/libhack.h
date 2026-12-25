#ifndef LIBHACK_H
#define LIBHACK_H

#include <stddef.h>

void *memcpy(void *destination, const void *source, size_t count);
void *memset(void *destination, int value, size_t count);
size_t strlen(const char *string);
int strcmp(const char *left, const char *right);
void *malloc(size_t size);
void free(void *pointer);

#endif
