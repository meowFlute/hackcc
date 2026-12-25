unsigned int strlen(const char *string)
{
	unsigned int length = 0;
	const unsigned char *text = (const unsigned char *)string;

	while (text[length] != 0)
		++length;
	return length;
}
