void *memcpy(void *destination, const void *source, unsigned int count)
{
	unsigned int index;
	unsigned char *to = (unsigned char *)destination;
	const unsigned char *from = (const unsigned char *)source;

	for (index = 0; index < count; ++index)
		to[index] = from[index];
	return destination;
}
