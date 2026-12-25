/* The backend maps this name to the live stack pointer, RAM[0]. */
extern volatile unsigned int __hack_sp;
#define SP __hack_sp

static unsigned int heap_top = 16384U;
static unsigned int *free_list;

void *malloc(unsigned int size)
{
	unsigned int *block;
	unsigned int *previous;
	unsigned int *next;
	unsigned int available;
	unsigned int block_address;

	if (size == 0U)
		return (void *)0;

	previous = (unsigned int *)0;
	block = free_list;
	while (block) {
		block_address = (unsigned int)block;
		if (block_address <= SP || block_address - SP < 256U) {
			if (previous)
				previous[1] = 0U;
			else
				free_list = (unsigned int *)0;
			break;
		}
		next = (unsigned int *)block[1];
		if (block[0] >= size) {
			if (previous)
				previous[1] = (unsigned int)next;
			else
				free_list = next;
			return (void *)(block + 2);
		}
		previous = block;
		block = next;
	}

	if (heap_top <= SP || heap_top - SP <= 258U)
		return (void *)0;
	available = heap_top - SP - 258U;
	if (size > available)
		return (void *)0;

	heap_top = heap_top - size - 2U;
	block = (unsigned int *)heap_top;
	block[0] = size;
	block[1] = 0U;
	return (void *)(block + 2);
}

void free(void *pointer)
{
	unsigned int *block;

	if (!pointer)
		return;
	block = (unsigned int *)pointer - 2;
	block[1] = (unsigned int)free_list;
	free_list = block;
}
