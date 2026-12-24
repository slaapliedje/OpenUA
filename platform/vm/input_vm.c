/*
 * VM input (ADR-0027): the host keeps the keyboard ring and the mouse, in
 * Atari scancodes and TOS Kbshift bits; the characters come from the TOS
 * US tables here, as on the Amiga and X11 ports.
 *
 * The clock is the host's 60 Hz tick. Nothing interrupts the guest, so the
 * engine's VBL task (the sound's) runs from here whenever the engine asks
 * for the time or its input, once per tick that has passed (sound_vm.c).
 */
#ifdef FRUA_VM

#include "input.h"
#include "vmcall.h"

extern void vm_vbl_poll(void);

unsigned long plat_ticks(void)
{
	vm_vbl_poll();
	return (unsigned long)vmcall0(VM_TICKS);
}

static const unsigned char k_tos_unshift[128] = {
	[0x01] = 27,
	[0x02] = '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=',
	[0x0E] = 8, 9,
	[0x10] = 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', 13,
	[0x1E] = 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
	[0x2B] = '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/',
	[0x39] = ' ',
	[0x4A] = '-',                       /* KP- */
	[0x4E] = '+',                       /* KP+ */
	[0x53] = 127,                       /* Del */
	[0x63] = '(', ')', '/', '*',        /* keypad chrome */
	[0x67] = '7', '8', '9', '4', '5', '6', '1', '2', '3', '0', '.', 13,
};

static const unsigned char k_tos_shift[128] = {
	[0x01] = 27,
	[0x02] = '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+',
	[0x0E] = 8, 9,
	[0x10] = 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', 13,
	[0x1E] = 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~',
	[0x2B] = '|', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?',
	[0x39] = ' ',
	[0x47] = '7', '8',                  /* Home, Up */
	[0x4A] = '-',
	[0x4B] = '4',                       /* Left */
	[0x4D] = '6', '+',                  /* Right, KP+ */
	[0x50] = '2',                       /* Down */
	[0x52] = '0', 127,                  /* Insert, Del */
	[0x63] = '(', ')', '/', '*',
	[0x67] = '7', '8', '9', '4', '5', '6', '1', '2', '3', '0', '.', 13,
};

int plat_kb_poll(unsigned char *out_scan, unsigned char *out_ascii)
{
	long e;
	unsigned char scan, kbs, ascii;

	vm_vbl_poll();
	e = vmcall0(VM_KB_POLL);
	if (e < 0)
		return 0;
	scan = (unsigned char)(e & 0xFF);
	kbs  = (unsigned char)(e >> 8);
	if (kbs & 0x08) {
		/* Alt chords deliver no character, as TOS's alternate keytable
		 * does: the Event Manager recovers the letter itself. */
		ascii = 0;
	} else {
		ascii = (kbs & 0x03) ? k_tos_shift[scan & 0x7F]
		                     : k_tos_unshift[scan & 0x7F];
		if ((kbs & 0x10) && ascii >= 'a' && ascii <= 'z')
			ascii = (unsigned char)(ascii - 'a' + 'A');
		if ((kbs & 0x04) && (ascii & 0x40))
			ascii &= 0x1F;              /* Ctrl-letter, TOS-style */
	}
	if (out_scan)  *out_scan  = scan;
	if (out_ascii) *out_ascii = ascii;
	return 1;
}

int plat_kb_avail(void)
{
	return vmcall0(VM_KB_AVAIL) > 0;
}

unsigned char plat_kb_shift(void)
{
	return (unsigned char)vmcall0(VM_KB_SHIFT);
}

unsigned char plat_kb_unshifted_char(unsigned char scan)
{
	return k_tos_unshift[scan & 0x7F];
}

void plat_mouse_pos(short *h, short *v)
{
	long p = vmcall0(VM_MOUSE_POS);

	if (h) *h = (short)(p >> 16);
	if (v) *v = (short)(p & 0xFFFF);
}

int plat_mouse_btn(void)
{
	return (int)(vmcall0(VM_MOUSE_BTN) & 1);
}

int plat_mouse_click_pending(void)
{
	return (vmcall0(VM_MOUSE_BTN) & 2) != 0;
}

int plat_mouse_take_click(void)
{
	return (int)vmcall0(VM_MOUSE_TAKE);
}

void plat_input_init(short screen_w, short screen_h)
{
	vmcall2(VM_INPUT_INIT, screen_w, screen_h);
}

void plat_input_shutdown(void)
{
}

#endif /* FRUA_VM */
