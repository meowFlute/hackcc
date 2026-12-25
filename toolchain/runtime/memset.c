void *memset(void *destination, int value, unsigned int count)
{
	unsigned int index;
	unsigned char *to = (unsigned char *)destination;
	unsigned char byte = (unsigned char)value;

	for (index = 0; index < count; ++index)
		to[index] = byte;
	return destination;
}
