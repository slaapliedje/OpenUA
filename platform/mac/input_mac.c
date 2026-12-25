/*
 * Mac input (ADR-0028): the Event Manager's keys become Atari scancodes
 * and TOS Kbshift bits, which is what the shim's Event Manager reads on
 * every port; the characters come from the TOS US tables, as on the VM.
 * The clock is TickCount, which is the Mac's own 60 Hz tick.
 *
 * Nothing calls the engine's VBL task by interrupt yet: it runs from here,
 * as on the VM (sound_mac.c).
 */
#ifdef FRUA_MAC

#include "mac_tb.h"
#include "input.h"

#define RING 64

static unsigned short s_ring[RING];	/* scan | kbshift << 8 */
static int s_head, s_tail;
static int s_clicks;
static unsigned long s_pumped;
static unsigned char s_shift;
static short s_scr_w = MAC_GW, s_scr_h = MAC_GH;

/* Mac virtual key code -> Atari scancode (US keyboard). */
static const unsigned char k_mac2st[128] = {
	0x1E, 0x1F, 0x20, 0x21, 0x23, 0x22, 0x2C, 0x2D,	/* a s d f h g z x */
	0x2E, 0x2F, 0x00, 0x30, 0x10, 0x11, 0x12, 0x13,	/* c v . b q w e r */
	0x15, 0x14, 0x02, 0x03, 0x04, 0x05, 0x07, 0x06,	/* y t 1 2 3 4 6 5 */
	0x0D, 0x0A, 0x08, 0x0C, 0x09, 0x0B, 0x1B, 0x18,	/* = 9 7 - 8 0 ] o */
	0x16, 0x1A, 0x17, 0x19, 0x1C, 0x26, 0x24, 0x28,	/* u [ i p Ret l j ' */
	0x25, 0x27, 0x2B, 0x33, 0x35, 0x31, 0x32, 0x34,	/* k ; \ , / n m . */
	0x0F, 0x39, 0x29, 0x0E, 0x00, 0x01, 0x00, 0x00,	/* Tab Spc ` BS . Esc */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x71, 0x00, 0x66, 0x00, 0x4E, 0x00, 0x00,	/* . KP. . KP* . KP+ */
	0x00, 0x00, 0x00, 0x65, 0x72, 0x00, 0x4A, 0x00,	/* KP/ Enter KP- */
	0x00, 0x00, 0x70, 0x6D, 0x6E, 0x6F, 0x6A, 0x6B,	/* KP0..KP5 */
	0x6C, 0x67, 0x00, 0x68, 0x69, 0x00, 0x00, 0x00,	/* KP6 KP7 . KP8 KP9 */
	0x3F, 0x40, 0x41, 0x3D, 0x42, 0x43, 0x00, 0x61,	/* F5 F6 F7 F3 F8 F9 . F11=Undo */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x44, 0x00, 0x00,	/* . . . . . F10 */
	0x00, 0x00, 0x62, 0x47, 0x00, 0x53, 0x3E, 0x00,	/* Help Home PgUp FwdDel F4 End */
	0x3C, 0x00, 0x3B, 0x4B, 0x4D, 0x50, 0x48, 0x00,	/* F2 PgDn F1 Left Right Down Up */
};

static const unsigned char k_tos_unshift[128] = {
	[0x01] = 27,
	[0x02] = '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=',
	[0x0E] = 8, 9,
	[0x10] = 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', 13,
	[0x1E] = 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
	[0x2B] = '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/',
	[0x39] = ' ',
	[0x4A] = '-',
	[0x4E] = '+',
	[0x53] = 127,
	[0x63] = '(', ')', '/', '*',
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
	[0x47] = '7', '8',
	[0x4A] = '-',
	[0x4B] = '4',
	[0x4D] = '6', '+',
	[0x50] = '2',
	[0x52] = '0', 127,
	[0x63] = '(', ')', '/', '*',
	[0x67] = '7', '8', '9', '4', '5', '6', '1', '2', '3', '0', '.', 13,
};

/* Mac modifiers -> TOS Kbshift: shift 0x02, control 0x04, option and
 * command both Alt 0x08 (the shim's Event Manager makes Alt the command
 * key, as on the Atari), caps lock 0x10. */
static unsigned char kbs_of(short m)
{
	unsigned char k = 0;

	if (m & shiftKey)    k |= 0x02;
	if (m & ControlKey)  k |= 0x04;
	if (m & (optionKey | cmdKey)) k |= 0x08;
	if (m & alphaLock)   k |= 0x10;
	return k;
}

void mac_input_key(unsigned char key_code, unsigned char ch, short modifiers)
{
	unsigned char scan = key_code < 128 ? k_mac2st[key_code] : 0;
	int next = (s_head + 1) % RING;

	(void)ch;
	s_shift = kbs_of(modifiers);
	if (scan == 0 || next == s_tail)
		return;
	s_ring[s_head] = (unsigned short)(scan | (s_shift << 8));
	s_head = next;
}

void mac_input_click(void)
{
	s_clicks = 1;			/* a latch, as on every port */
}

void mac_pump(void)
{
	EventRecord ev;
	unsigned long now = TickCount();
	WindowPtr w;
	short part;

	if (now == s_pumped)
		return;
	s_pumped = now;
	while (WaitNextEvent(everyEvent, &ev, 0, NULL)) {
		switch (ev.what) {
		case keyDown:
		case autoKey:
			mac_input_key((unsigned char)((ev.message & keyCodeMask) >> 8),
			              (unsigned char)(ev.message & charCodeMask), ev.modifiers);
			break;
		case mouseDown:
			part = FindWindow(ev.where, &w);
			if (part == inContent && w == mac_window())
				mac_input_click();
			else if (part == inDrag && w != NULL)
				DragWindow(w, ev.where, &qd.screenBits.bounds);
			else if (part == inSysWindow && w != NULL)
				SystemClick(&ev, w);
			break;
		case updateEvt:
			w = (WindowPtr)ev.message;
			BeginUpdate(w);
			if (w == mac_window())
				mac_redraw();
			EndUpdate(w);
			break;
		default:
			break;
		}
	}
	s_shift = kbs_of((short)(ev.modifiers));
}

unsigned long plat_ticks(void)
{
	mac_vbl_poll();
	mac_pump();
	return TickCount();
}

int plat_kb_poll(unsigned char *out_scan, unsigned char *out_ascii)
{
	unsigned short e;
	unsigned char scan, kbs, ascii;

	mac_vbl_poll();
	mac_pump();
	if (s_tail == s_head)
		return 0;
	e = s_ring[s_tail];
	s_tail = (s_tail + 1) % RING;
	scan = (unsigned char)(e & 0xFF);
	kbs  = (unsigned char)(e >> 8);
	if (kbs & 0x08) {
		ascii = 0;
	} else {
		ascii = (kbs & 0x03) ? k_tos_shift[scan & 0x7F]
		                     : k_tos_unshift[scan & 0x7F];
		if ((kbs & 0x10) && ascii >= 'a' && ascii <= 'z')
			ascii = (unsigned char)(ascii - 'a' + 'A');
		if ((kbs & 0x04) && (ascii & 0x40))
			ascii &= 0x1F;
	}
	if (out_scan)  *out_scan  = scan;
	if (out_ascii) *out_ascii = ascii;
	return 1;
}

int plat_kb_avail(void)
{
	mac_pump();
	return s_tail != s_head;
}

unsigned char plat_kb_shift(void)
{
	mac_pump();
	return s_shift;
}

unsigned char plat_kb_unshifted_char(unsigned char scan)
{
	return k_tos_unshift[scan & 0x7F];
}

void plat_mouse_pos(short *h, short *v)
{
	Point p;
	GrafPtr old;
	WindowPtr w = mac_window();
	short x = 0, y = 0;

	if (w != NULL) {
		GetPort(&old);
		SetPort((GrafPtr)w);
		GetMouse(&p);
		SetPort(old);
		x = (short)(p.h / mac_scale());
		y = (short)(p.v / mac_scale());
	}
	if (x < 0) x = 0;
	if (y < 0) y = 0;
	if (x >= s_scr_w) x = (short)(s_scr_w - 1);
	if (y >= s_scr_h) y = (short)(s_scr_h - 1);
	if (h) *h = x;
	if (v) *v = y;
}

int plat_mouse_btn(void)
{
	return Button() ? 1 : 0;
}

int plat_mouse_click_pending(void)
{
	mac_pump();
	return s_clicks > 0;
}

int plat_mouse_take_click(void)
{
	if (s_clicks <= 0)
		return 0;
	s_clicks = 0;
	return 1;
}

void plat_input_init(short screen_w, short screen_h)
{
	s_scr_w = screen_w > 0 ? screen_w : MAC_GW;
	s_scr_h = screen_h > 0 ? screen_h : MAC_GH;
}

void plat_input_shutdown(void)
{
}

#endif /* FRUA_MAC */
