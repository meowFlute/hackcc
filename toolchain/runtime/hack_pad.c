#include <hackpad.h>
#include <hack.h>

unsigned int hack_pad(void)
{
	unsigned int key;

	key = *HACK_KBD;
	if (key & PAD_ANY)
		return key & 0x0fffU;
	switch (key) {
	case 130: return PAD_LEFT;
	case 131: return PAD_UP;
	case 132: return PAD_RIGHT;
	case 133: return PAD_DOWN;
	case ' ':
	case 'z': return PAD_A;
	case 'x': return PAD_B;
	case 128: return PAD_START;
	case 140: return PAD_SELECT;
	}
	return 0;
}
