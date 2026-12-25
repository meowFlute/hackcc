/*
 * Arrays of variable size. Each is a block of the heap: a pointer to the array
 * that the same call of a function made before, then the array.
 */
void *malloc(unsigned int size);
void free(void *pointer);

/*
 * Free those newer than `keep`, beginning with `last`, and make one of `size`
 * words, or none for 0. Without memory for it, stay here: C has no way to tell
 * the program.
 */
unsigned int *__hack_vla(unsigned int *last, unsigned int *keep,
    unsigned int size)
{
	unsigned int *block;

	while (last && last != keep) {
		block = last - 1;
		last = (unsigned int *)*block;
		free(block);
	}
	if (!size)
		return last;
	block = malloc(size + 1U);
	while (!block)
		;
	*block = (unsigned int)last;
	return block + 1;
}
