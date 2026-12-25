#include <hack.h>

/* 5 by 7 pixels in a cell of 8 by 8. A word has two rows of the cell, the
 * upper one in the low byte, with the leftmost pixel in the lowest bit. */
static unsigned int font[95][4] = {
	{0x0000U, 0x0000U, 0x0000U, 0x0000U}, /* ' ' */
	{0x0808U, 0x0808U, 0x0008U, 0x0008U}, /* '!' */
	{0x1414U, 0x0000U, 0x0000U, 0x0000U}, /* '"' */
	{0x3e14U, 0x1414U, 0x143eU, 0x0014U}, /* '#' */
	{0x3C08U, 0x1C0AU, 0x1E28U, 0x0008U}, /* '$' */
	{0x1022U, 0x0408U, 0x0022U, 0x0000U}, /* '%' */
	{0x120cU, 0x040aU, 0x122aU, 0x002cU}, /* '&' */
	{0x0808U, 0x0000U, 0x0000U, 0x0000U}, /* "'" */
	{0x0810U, 0x0404U, 0x0804U, 0x0010U}, /* '(' */
	{0x0804U, 0x1010U, 0x0810U, 0x0004U}, /* ')' */
	{0x2a00U, 0x3e1cU, 0x2a1cU, 0x0000U}, /* '*' */
	{0x0800U, 0x3e08U, 0x0808U, 0x0000U}, /* '+' */
	{0x0000U, 0x0000U, 0x0800U, 0x0004U}, /* ',' */
	{0x0000U, 0x3e00U, 0x0000U, 0x0000U}, /* '-' */
	{0x0000U, 0x0000U, 0x0000U, 0x0008U}, /* '.' */
	{0x1020U, 0x0408U, 0x0002U, 0x0000U}, /* '/' */
	{0x221cU, 0x2a32U, 0x2226U, 0x001cU}, /* '0' */
	{0x0c08U, 0x0808U, 0x0808U, 0x001cU}, /* '1' */
	{0x221cU, 0x1020U, 0x0408U, 0x003eU}, /* '2' */
	{0x201eU, 0x1c20U, 0x2020U, 0x001eU}, /* '3' */
	{0x1810U, 0x1214U, 0x103eU, 0x0010U}, /* '4' */
	{0x023eU, 0x1e02U, 0x2020U, 0x001eU}, /* '5' */
	{0x0418U, 0x1e02U, 0x2222U, 0x001cU}, /* '6' */
	{0x203eU, 0x0810U, 0x0404U, 0x0004U}, /* '7' */
	{0x221cU, 0x1c22U, 0x2222U, 0x001cU}, /* '8' */
	{0x221cU, 0x3c22U, 0x1020U, 0x000cU}, /* '9' */
	{0x0800U, 0x0008U, 0x0808U, 0x0000U}, /* ':' */
	{0x0800U, 0x0008U, 0x0808U, 0x0004U}, /* ';' */
	{0x0810U, 0x0204U, 0x0804U, 0x0010U}, /* '<' */
	{0x3e00U, 0x3e00U, 0x0000U, 0x0000U}, /* '=' */
	{0x0804U, 0x2010U, 0x0810U, 0x0004U}, /* '>' */
	{0x221cU, 0x1020U, 0x0008U, 0x0008U}, /* '?' */
	{0x221cU, 0x2a3aU, 0x023aU, 0x001cU}, /* '@' */
	{0x221cU, 0x3e22U, 0x2222U, 0x0022U}, /* 'A' */
	{0x221eU, 0x1e22U, 0x2222U, 0x001eU}, /* 'B' */
	{0x221cU, 0x0202U, 0x2202U, 0x001cU}, /* 'C' */
	{0x221eU, 0x2222U, 0x2222U, 0x001eU}, /* 'D' */
	{0x023eU, 0x1e02U, 0x0202U, 0x003eU}, /* 'E' */
	{0x023eU, 0x1e02U, 0x0202U, 0x0002U}, /* 'F' */
	{0x221cU, 0x3a02U, 0x2222U, 0x003cU}, /* 'G' */
	{0x2222U, 0x3e22U, 0x2222U, 0x0022U}, /* 'H' */
	{0x081cU, 0x0808U, 0x0808U, 0x001cU}, /* 'I' */
	{0x1038U, 0x1010U, 0x1212U, 0x000cU}, /* 'J' */
	{0x1222U, 0x060aU, 0x120aU, 0x0022U}, /* 'K' */
	{0x0202U, 0x0202U, 0x0202U, 0x003eU}, /* 'L' */
	{0x3622U, 0x2a2aU, 0x2222U, 0x0022U}, /* 'M' */
	{0x2622U, 0x322aU, 0x2222U, 0x0022U}, /* 'N' */
	{0x221cU, 0x2222U, 0x2222U, 0x001cU}, /* 'O' */
	{0x221eU, 0x1e22U, 0x0202U, 0x0002U}, /* 'P' */
	{0x221cU, 0x2222U, 0x122aU, 0x002cU}, /* 'Q' */
	{0x221eU, 0x1e22U, 0x120aU, 0x0022U}, /* 'R' */
	{0x023cU, 0x1c02U, 0x2020U, 0x001eU}, /* 'S' */
	{0x083eU, 0x0808U, 0x0808U, 0x0008U}, /* 'T' */
	{0x2222U, 0x2222U, 0x2222U, 0x001cU}, /* 'U' */
	{0x2222U, 0x2222U, 0x1422U, 0x0008U}, /* 'V' */
	{0x2222U, 0x2a22U, 0x2a2aU, 0x0014U}, /* 'W' */
	{0x2222U, 0x0814U, 0x2214U, 0x0022U}, /* 'X' */
	{0x2222U, 0x0814U, 0x0808U, 0x0008U}, /* 'Y' */
	{0x203eU, 0x0810U, 0x0204U, 0x003eU}, /* 'Z' */
	{0x041cU, 0x0404U, 0x0404U, 0x001cU}, /* '[' */
	{0x0402U, 0x1008U, 0x0020U, 0x0000U}, /* '\\' */
	{0x101cU, 0x1010U, 0x1010U, 0x001cU}, /* ']' */
	{0x1408U, 0x0022U, 0x0000U, 0x0000U}, /* '^' */
	{0x0000U, 0x0000U, 0x0000U, 0x003eU}, /* '_' */
	{0x0804U, 0x0010U, 0x0000U, 0x0000U}, /* '`' */
	{0x0000U, 0x201cU, 0x223cU, 0x003cU}, /* 'a' */
	{0x0202U, 0x221eU, 0x2222U, 0x001eU}, /* 'b' */
	{0x0000U, 0x021cU, 0x2202U, 0x001cU}, /* 'c' */
	{0x2020U, 0x223cU, 0x2222U, 0x003cU}, /* 'd' */
	{0x0000U, 0x221cU, 0x023eU, 0x001cU}, /* 'e' */
	{0x0418U, 0x1e04U, 0x0404U, 0x0004U}, /* 'f' */
	{0x0000U, 0x223CU, 0x3C22U, 0x1C20U}, /* 'g' */
	{0x0202U, 0x221eU, 0x2222U, 0x0022U}, /* 'h' */
	{0x0008U, 0x080cU, 0x0808U, 0x001cU}, /* 'i' */
	{0x0010U, 0x1018U, 0x1210U, 0x000cU}, /* 'j' */
	{0x0202U, 0x0a12U, 0x0a06U, 0x0012U}, /* 'k' */
	{0x080cU, 0x0808U, 0x0808U, 0x001cU}, /* 'l' */
	{0x0000U, 0x2a16U, 0x2a2aU, 0x002aU}, /* 'm' */
	{0x0000U, 0x221eU, 0x2222U, 0x0022U}, /* 'n' */
	{0x0000U, 0x221cU, 0x2222U, 0x001cU}, /* 'o' */
	{0x0000U, 0x221EU, 0x1E22U, 0x0202U}, /* 'p' */
	{0x0000U, 0x223CU, 0x3C22U, 0x2020U}, /* 'q' */
	{0x0000U, 0x261aU, 0x0202U, 0x0002U}, /* 'r' */
	{0x0000U, 0x023cU, 0x201cU, 0x001eU}, /* 's' */
	{0x0404U, 0x041eU, 0x2404U, 0x0018U}, /* 't' */
	{0x0000U, 0x2222U, 0x3222U, 0x002cU}, /* 'u' */
	{0x0000U, 0x2222U, 0x1422U, 0x0008U}, /* 'v' */
	{0x0000U, 0x2a22U, 0x2a2aU, 0x0014U}, /* 'w' */
	{0x0000U, 0x1422U, 0x1408U, 0x0022U}, /* 'x' */
	{0x0000U, 0x2222U, 0x3C22U, 0x1C20U}, /* 'y' */
	{0x0000U, 0x103eU, 0x0408U, 0x003eU}, /* 'z' */
	{0x0810U, 0x0408U, 0x0808U, 0x0010U}, /* '{' */
	{0x0808U, 0x0808U, 0x0808U, 0x0008U}, /* '|' */
	{0x0804U, 0x1008U, 0x0808U, 0x0004U}, /* '}' */
	{0x0000U, 0x1a24U, 0x0000U, 0x0000U}  /* '~' */
};
/* the same with the two bytes of each word exchanged, made when first needed */
static unsigned int swapped[95][4];

static unsigned int cursor_column;
static unsigned int cursor_row;

static void swap_font(void)
{
	unsigned int *from;
	unsigned int *to;
	unsigned int word;

	to = swapped[0];
	for (from = font[0]; from < font[95]; ++from) {
		word = *from;
		*to++ = (word << 8) | (word >> 8);
	}
}

static void draw_cell(unsigned int column, unsigned int row,
		      unsigned int character)
{
	volatile unsigned int *screen;
	unsigned int *upper;
	unsigned int *lower;
	unsigned int mask;
	unsigned int count;

	if (!swapped[1][0])
		swap_font();
	character -= 32U;
	screen = HACK_SCREEN + row * 256U + column / 2U;
	if (column & 1U) {
		mask = 0xff00U;
		upper = swapped[character];
		lower = font[character];
	} else {
		mask = 0x00ffU;
		upper = font[character];
		lower = swapped[character];
	}
	for (count = 4U; count; --count) {
		*screen = (*screen & ~mask) | (*upper++ & mask);
		screen += 32;
		*screen = (*screen & ~mask) | (*lower++ & mask);
		screen += 32;
	}
}

/* a row of text; assigning it copies the words in a fast loop */
struct text_row { unsigned int words[256]; };
#define ROW(n) (*(struct text_row *)(HACK_SCREEN_BASE + (n) * 256U))

static void clear_row(unsigned int row)
{
	volatile unsigned int *word;
	unsigned int count;

	word = HACK_SCREEN + row * 256U;
	for (count = 32U; count; --count) {
		word[0] = 0U;
		word[1] = 0U;
		word[2] = 0U;
		word[3] = 0U;
		word[4] = 0U;
		word[5] = 0U;
		word[6] = 0U;
		word[7] = 0U;
		word += 8;
	}
}

static void scroll_screen(void)
{
	unsigned int row;

	for (row = 0U; row < 31U; ++row)
		ROW(row) = ROW(row + 1U);
	clear_row(31U);
}

static void advance_row(void)
{
	++cursor_row;
	if (cursor_row >= 32U) {
		scroll_screen();
		cursor_row = 31U;
	}
}

void hack_screen_clear(void)
{
	for (cursor_row = 32U; cursor_row; --cursor_row)
		clear_row(cursor_row - 1U);
	cursor_column = 0U;
}

void hack_cursor(int column, int row)
{
	cursor_column = (unsigned int)column & 63U;
	cursor_row = (unsigned int)row & 31U;
}

int hack_column(void)
{
	return (int)cursor_column;
}

int hack_row(void)
{
	return (int)cursor_row;
}

void hack_invert(void)
{
	volatile unsigned int *screen;
	unsigned int mask;
	unsigned int count;

	mask = cursor_column & 1U ? 0xff00U : 0x00ffU;
	screen = HACK_SCREEN + cursor_row * 256U + cursor_column / 2U;
	for (count = 8U; count; --count) {
		*screen ^= mask;
		screen += 32;
	}
}

void hack_putc(int ch)
{
	unsigned int character;

	if (ch < 0 || ch > 127)
		ch = '?';
	character = (unsigned int)ch;
	if (character == 10U) {
		cursor_column = 0U;
		advance_row();
		return;
	}
	if (character == 13U) {
		cursor_column = 0U;
		return;
	}
	if (character == 8U) {
		if (cursor_column == 0U && cursor_row == 0U)
			return;
		if (cursor_column == 0U) {
			--cursor_row;
			cursor_column = 63U;
		} else {
			--cursor_column;
		}
		draw_cell(cursor_column, cursor_row, 32U);
		return;
	}
	if (character == 9U) {
		cursor_column = (cursor_column / 8U + 1U) * 8U;
		if (cursor_column >= 64U) {
			cursor_column = 0U;
			advance_row();
		}
		return;
	}
	if (character < 32U || character >= 127U)
		return;

	draw_cell(cursor_column, cursor_row, character);
	++cursor_column;
	if (cursor_column >= 64U) {
		cursor_column = 0U;
		advance_row();
	}
}
