/*
 * malloc and free. The heap grows down from the screen towards the stack. A
 * block is a word with its size, not counting that word, and the words that the
 * caller gets; a free one has the next free block in the first of these. The
 * list of free blocks is in the order of their addresses. No two of them are
 * adjacent, and none is the lowest block of the heap: that goes back to the room
 * between heap and stack.
 */
struct block {
	unsigned int size;
	struct block *next;
};
#define AFTER(b)	((struct block *)((unsigned int *)(b) + 1 + (b)->size))

/* What must stay free above the stack */
#define GUARD		256U

/* The backend maps this name to the live stack pointer, RAM[0]. */
extern volatile unsigned int __hack_sp;

static struct block *heap = (struct block *)16384;
static struct block *free_list;

void *malloc(unsigned int size)
{
	struct block **link, *b;
	unsigned int limit;

	if (size == 0U)
		return (void *)0;
	for (link = &free_list; (b = *link) != 0; link = &b->next) {
		if (b->size < size)
			continue;
		if (b->size - size < 2U)
			*link = b->next;
		else {			/* the upper part of it */
			b->size -= size + 1U;
			b = AFTER(b);
			b->size = size;
		}
		return (unsigned int *)b + 1;
	}
	limit = __hack_sp + GUARD;
	if ((unsigned int)heap <= limit || (unsigned int)heap - limit <= size)
		return (void *)0;
	heap = (struct block *)((unsigned int *)heap - size - 1);
	heap->size = size;
	return (unsigned int *)heap + 1;
}

void free(void *pointer)
{
	struct block *b, *before, *next;

	if (!pointer)
		return;
	b = (struct block *)((unsigned int *)pointer - 1);
	before = 0;
	for (next = free_list; next && next < b; next = next->next)
		before = next;
	if (b == heap) {
		heap = AFTER(b);
		if (heap == next) {
			heap = AFTER(next);
			next = next->next;
		}
		free_list = next;
		return;
	}
	if (AFTER(b) == next) {
		b->size += next->size + 1U;
		next = next->next;
	}
	b->next = next;
	if (!before)
		free_list = b;
	else if (AFTER(before) == b) {
		before->size += b->size + 1U;
		before->next = next;
	} else
		before->next = b;
}
