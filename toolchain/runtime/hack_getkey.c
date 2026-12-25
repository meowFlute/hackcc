int hack_getkey(void)
{
	volatile const unsigned int *keyboard =
		(volatile const unsigned int *)24576U;

	return (int)*keyboard;
}
