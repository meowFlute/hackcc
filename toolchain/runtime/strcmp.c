int strcmp(const char *left, const char *right)
{
	unsigned int index = 0;
	const unsigned char *first = (const unsigned char *)left;
	const unsigned char *second = (const unsigned char *)right;

	while (first[index] == second[index] && first[index] != 0)
		++index;
	if (first[index] < second[index])
		return -1;
	if (first[index] > second[index])
		return 1;
	return 0;
}
