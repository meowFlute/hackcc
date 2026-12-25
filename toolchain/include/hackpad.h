/* hackpad.h -- a SNES controller on the keyboard port.
 *
 * The emulator puts all twelve buttons into the one word at RAM[24576]: bit 15
 * is set while any button is down, which no key does, and bits 0-11 are the
 * buttons in the order in which a real SNES pad shifts them out.  Every
 * combination of buttons is thus one "character", and in assembly
 *
 *     @KBD
 *     D=M
 *     @PAD
 *     D;JLT       // a negative character comes from the pad
 */
#ifndef HACKPAD_H
#define HACKPAD_H

#define PAD_ANY    0x8000U
#define PAD_B      0x0001U
#define PAD_Y      0x0002U
#define PAD_SELECT 0x0004U
#define PAD_START  0x0008U
#define PAD_UP     0x0010U
#define PAD_DOWN   0x0020U
#define PAD_LEFT   0x0040U
#define PAD_RIGHT  0x0080U
#define PAD_A      0x0100U
#define PAD_X      0x0200U
#define PAD_L      0x0400U
#define PAD_R      0x0800U

/* The buttons that are down now.  Without a pad, the arrow keys, space or z (A),
 * x (B), Enter (Start) and Esc (Select) do. */
unsigned int hack_pad(void);

#endif
