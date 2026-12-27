/*
 * The screen, keyboard and mouse for the guest on DOS (ADR-0029), in
 * place of video.c's SDL. Open Watcom, 32-bit flat (DOS/32A): the first
 * megabyte is mapped one to one, so the VGA frame is at 0xA0000 and the
 * BIOS data area at 0x400.
 *
 * VGA mode 13h is the engine's own frame, 320x200 in 256 colours, so a
 * present is a copy of the rows and a palette write goes to the DAC.
 * Keys come from the BIOS (INT 16h): a PC's set-1 scancodes ARE the
 * Atari's for the main keys, the arrows and F1..F10, and its shift bits
 * are TOS Kbshift's but for Caps Lock. The mouse is INT 33h.
 *
 * The clock is the BIOS tick count with the PIT's counter inside the
 * tick, about a microsecond.
 *
 * For runs with no one at the keyboard (DOSBox on a private display):
 * UAVM_KEYS="ms:Key,..." as on the other hosts (names below),
 * UAVM_SHOTS="ms,ms,..." writes SHOT1.PPM, SHOT2.PPM ... at those times,
 * UAVM_QUIT=ms ends the run. F12 writes UAVMSHOT.PPM.
 */
#include <stdlib.h>
#include <string.h>
#include <conio.h>
#include <i86.h>

#include "m68k.h"
#include "uavm.h"

#define GW 320
#define GH 200

void vm_stats(void);			/* uavm.c */

static uint8_t  s_frame[GW * GH];
static uint8_t  s_pal[256][3];
static int      s_up;

/* --- the clock ------------------------------------------------------------ */

static uint64_t pit_now(void)
{
	volatile uint32_t *ticks = (volatile uint32_t *)0x46c;
	uint32_t t0, t1;
	unsigned lo, hi, cnt;

	do {
		t0 = *ticks;
		_disable();
		outp(0x43, 0x00);		/* latch channel 0 */
		lo = inp(0x40);
		hi = inp(0x40);
		_enable();
		t1 = *ticks;
	} while (t0 != t1);
	cnt = hi << 8 | lo;
	/* the counter runs down from 65536 once a tick */
	return (uint64_t)t0 * 65536u + (65536u - (cnt ? cnt : 65536u));
}

static uint64_t s_pit0;
static uint32_t s_ms_last;		/* the last reading, never run back */
static uint64_t s_ms_cyc;		/* vm_cycle_count() at that reading */

/* Channel 0 in mode 2 (rate generator, divisor 65536: the BIOS's own rate)
 * so the count runs down once a tick. Many BIOSes leave it in mode 3,
 * where it runs down by two, twice a tick, and pit_now would be wrong.
 * Put back as mode 3 at exit. */
static void pit_restore(void)
{
	_disable();
	outp(0x43, 0x36);
	outp(0x40, 0);
	outp(0x40, 0);
	_enable();
}

static void pit_setup(void)
{
	_disable();
	outp(0x43, 0x34);
	outp(0x40, 0);
	outp(0x40, 0);
	_enable();
	atexit(pit_restore);
}

/* The time from the timer chip. Slow: port reads, and on a DOS extender or
 * a V86 layer each one may trap. */
static uint32_t host_ms_exact(void)
{
	uint32_t ms;

	if (s_pit0 == 0) {
		pit_setup();
		s_pit0 = pit_now();
	}
	/* 1193182 PIT counts a second; past midnight the BIOS count resets,
	 * which a session that long can live with */
	ms = (uint32_t)((pit_now() - s_pit0) * 1000u / 1193182u);
	/* Never backwards. If the counter reloads after it is latched but
	 * before the BIOS has counted that tick (interrupts are off while we
	 * read), the reading is a tick (55 ms) early: hold the last time. */
	if ((int32_t)(ms - s_ms_last) > 0)
		s_ms_last = ms;
	s_ms_cyc = vm_cycle_count();
	return s_ms_last;
}

/* The time, read from the chip again only once the guest has run about
 * a millisecond of 68k cycles since the last reading: the engine asks
 * for the time (and _hz_200) thousands of times a second. */
#define MS_CYCLES 10000u

uint32_t host_ms(void)
{
	if (s_pit0 != 0 && vm_cycle_count() - s_ms_cyc < MS_CYCLES)
		return s_ms_last;
	return host_ms_exact();
}

/* Read the chip again now: for a wait with no 68k cycles run, such as a
 * file read, where host_ms would hold the time it was asked last. */
uint32_t host_ms_fresh(void)
{
	return host_ms_exact();
}

/* --- the screen ------------------------------------------------------------ */

static void set_mode(int m)
{
	union REGS r;

	memset(&r, 0, sizeof r);
	r.w.ax = (unsigned short)m;
	int386(0x10, &r, &r);
}

/* The video BIOS points INT 43h (the 8x8 font) and INT 1Fh (its upper
 * half) at the font of each mode it sets, and DOS/32A warns at exit about
 * a real-mode vector that changed ("warning 9003: real mode interrupt
 * vector has been modified: INT 43h"). Kept and put back as they were. */
static uint32_t s_vec43, s_vec1f;

static volatile uint32_t *ivt(int n)
{
	return (volatile uint32_t *)(uintptr_t)(n * 4);
}

static void restore_text(void)
{
	if (s_up) {
		s_up = 0;
		set_mode(0x03);
		_disable();
		*ivt(0x43) = s_vec43;
		*ivt(0x1f) = s_vec1f;
		_enable();
	}
}

int video_init(void)
{
	if (s_up)
		return 0;
	s_vec43 = *ivt(0x43);
	s_vec1f = *ivt(0x1f);
	set_mode(0x13);
	s_up = 1;
	atexit(restore_text);
	return 0;
}

void video_flush(int force)
{
	(void)force;			/* the frame is on the screen already */
}

void video_present(uint32_t pixels, uint32_t pitch, int y0, int y1)
{
	uint8_t *vga = (uint8_t *)0xa0000;
	int y;

	if (y0 < 0) y0 = 0;
	if (y1 > GH) y1 = GH;
	if (pitch < GW)
		return;
	for (y = y0; y < y1; y++)
		if (in_ram(pixels + (uint32_t)y * pitch, GW)) {
			memcpy(s_frame + y * GW, g_ram + pixels + (uint32_t)y * pitch, GW);
			if (s_up)
				memcpy(vga + y * GW, s_frame + y * GW, GW);
		}
}

void video_palette(uint32_t entries, int first, int count, int stride)
{
	int i;

	if (stride < 3)
		stride = 3;
	if (first < 0 || first > 255)
		return;
	if (s_up)
		outp(0x3c8, first);
	for (i = 0; i < count && first + i < 256; i++) {
		uint32_t a = entries + (uint32_t)(i * stride);
		uint8_t *c = s_pal[first + i];

		c[0] = (uint8_t)rd8(a);
		c[1] = (uint8_t)rd8(a + 1);
		c[2] = (uint8_t)rd8(a + 2);
		if (s_up) {			/* the DAC takes 6 bits a gun */
			outp(0x3c9, c[0] >> 2);
			outp(0x3c9, c[1] >> 2);
			outp(0x3c9, c[2] >> 2);
		}
	}
}

/* The frame as the guest has it, as PPM. */
void video_shot(const char *path)
{
	FILE *f = fopen(path, "wb");
	int i;

	if (f == NULL)
		return;
	fprintf(f, "P6\n%d %d\n255\n", GW, GH);
	for (i = 0; i < GW * GH; i++)
		fwrite(s_pal[s_frame[i]], 1, 3, f);
	fclose(f);
}

/* --- input ---------------------------------------------------------------- */

#define KB_RING 64
static uint16_t s_ring[KB_RING];		/* kbshift << 8 | scan */
static int      s_head, s_tail;
static int      s_kbshift;
static int      s_mx = GW / 2, s_my = GH / 2, s_btn, s_click;
static int      s_scr_w = GW, s_scr_h = GH;
static int      s_mouse;

static void push(int v)
{
	if ((s_head + 1) % KB_RING != s_tail) {
		s_ring[s_head] = (uint16_t)v;
		s_head = (s_head + 1) % KB_RING;
	}
}

/* BIOS shift flags -> TOS Kbshift (Caps Lock is bit 6 on a PC, 4 on TOS) */
static int kbshift_bios(void)
{
	union REGS r;
	int b, k;

	memset(&r, 0, sizeof r);
	r.h.ah = 0x12;
	int386(0x16, &r, &r);
	b = r.w.ax & 0xff;
	k = b & 0x0f;
	if (b & 0x40)
		k |= 0x10;
	return k;
}

/* a BIOS scancode -> the Atari's, 0 for a key the engine has none for */
static int atari_of_bios(int sc)
{
	if (sc >= 0x01 && sc <= 0x53)
		return sc;			/* set 1 = the ST's (keypad too) */
	switch (sc) {
	case 0x85: return 0x61;		/* F11 = Undo */
	case 0x47 + 0x80: return 0x47;
	default:   return 0;
	}
}

static void read_keys(void)
{
	union REGS r;

	for (;;) {
		int sc;

		/* a key waiting? int386 returns no zero flag for INT 16h AH=11h,
		 * so ask the BIOS buffer: head == tail is empty */
		if (*(volatile uint16_t *)0x41a == *(volatile uint16_t *)0x41c)
			break;
		memset(&r, 0, sizeof r);
		r.h.ah = 0x10;
		int386(0x16, &r, &r);
		sc = r.h.ah;
		s_kbshift = kbshift_bios();
		if (sc == 0x86) {		/* F12: the host's screenshot */
			video_shot(getenv("UAVM_SHOT") != NULL ? getenv("UAVM_SHOT") : "UAVMSHOT.PPM");
			continue;
		}
		sc = atari_of_bios(sc);
		if (sc != 0)
			push(s_kbshift << 8 | sc);
	}
	s_kbshift = kbshift_bios();
}

static void read_mouse(void)
{
	union REGS r;
	int b;

	if (!s_mouse)
		return;
	memset(&r, 0, sizeof r);
	r.w.ax = 0x0003;
	int386(0x33, &r, &r);
	b = r.w.bx & 1;
	s_mx = r.w.cx;
	s_my = r.w.dx;
	if (s_mx >= s_scr_w) s_mx = s_scr_w - 1;
	if (s_my >= s_scr_h) s_my = s_scr_h - 1;
	if (b && !s_btn)
		s_click = 1;
	/* a press and release between two reads */
	memset(&r, 0, sizeof r);
	r.w.ax = 0x0005;
	r.w.bx = 0;
	int386(0x33, &r, &r);
	if (r.w.bx != 0)
		s_click = 1;
	if ((b != s_btn || r.w.bx != 0) && getenv("UAVM_LOG") != NULL)
		fprintf(stderr, "uavm: mouse button %d (%d presses) at %d,%d, %u ms\n",
		        b, r.w.bx, s_mx, s_my, (unsigned)host_ms());
	s_btn = b;
}

/* UAVM_KEYS names: letters, digits, and these */
static int atari_of_name(const char *n)
{
	static const struct { const char *n; int sc; } t[] = {
		{ "Return", 0x1c }, { "Escape", 0x01 }, { "Space", 0x39 },
		{ "Backspace", 0x0e }, { "Tab", 0x0f }, { "Up", 0x48 },
		{ "Down", 0x50 }, { "Left", 0x4b }, { "Right", 0x4d },
		{ "Home", 0x47 }, { "Insert", 0x52 }, { "Delete", 0x53 },
	};
	static const char row_q[] = "qwertyuiop", row_a[] = "asdfghjkl", row_z[] = "zxcvbnm";
	const char *p;
	unsigned i;

	for (i = 0; i < sizeof t / sizeof t[0]; i++)
		if (!strcmp(n, t[i].n))
			return t[i].sc;
	if (n[0] == 'F' && n[1] >= '1' && n[1] <= '9') {
		int f = atoi(n + 1);
		if (f >= 1 && f <= 10)
			return 0x3b + f - 1;
	}
	if (n[1] == 0) {
		char c = n[0];
		if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
		if (c >= '1' && c <= '9') return 0x02 + c - '1';
		if (c == '0') return 0x0b;
		if ((p = strchr(row_q, c)) != NULL) return 0x10 + (int)(p - row_q);
		if ((p = strchr(row_a, c)) != NULL) return 0x1e + (int)(p - row_a);
		if ((p = strchr(row_z, c)) != NULL) return 0x2c + (int)(p - row_z);
	}
	return 0;
}

static void scripted(uint32_t now)
{
	static const char *keys, *shots, *quit;
	static int started, nshot;
	char name[32];
	unsigned long at;
	int n;

	if (!started) {
		started = 1;
		keys = getenv("UAVM_KEYS");
		shots = getenv("UAVM_SHOTS");
		quit = getenv("UAVM_QUIT");
	}
	while (keys != NULL && *keys && sscanf(keys, "%lu:%31[^,]%n", &at, name, &n) == 2) {
		int a;

		if (now < at)
			break;
		keys += n;
		if (*keys == ',')
			keys++;
		if ((a = atari_of_name(name)) != 0)
			push(a);
	}
	while (shots != NULL && *shots && sscanf(shots, "%lu%n", &at, &n) == 1) {
		char p[16];

		if (now < at)
			break;
		shots += n;
		if (*shots == ',')
			shots++;
		sprintf(p, "SHOT%d.PPM", ++nshot);
		video_shot(p);
		vm_stats();
	}
	if (quit != NULL && now >= (uint32_t)strtoul(quit, NULL, 10))
		g_quit = 1;
}

void input_pump(void)
{
	static uint32_t last_in;
	uint32_t now = host_ms();

	midi_pump();
	scripted(now);
	/* the keyboard and the mouse every few ms, not on every call: each is
	 * a BIOS call (audio_poll keeps its own 2 ms) */
	audio_poll();
	if (now - last_in >= 4) {
		last_in = now;
		read_keys();
		read_mouse();
	}
	if (g_quit)
		m68k_end_timeslice();
}

void host_idle_until(uint32_t ms)
{
	/* DOS has nothing else to run: wait here, watching the keys */
	while ((int32_t)(ms - host_ms_exact()) > 0 && !g_quit) {
		input_pump();
		if (s_head != s_tail || s_click)
			break;
	}
}

int32_t input_kb_poll(void)
{
	uint16_t v;

	if (s_tail == s_head)
		return -1;
	v = s_ring[s_tail];
	s_tail = (s_tail + 1) % KB_RING;
	return v;
}

int input_kb_avail(void)   { return (s_head - s_tail + KB_RING) % KB_RING; }
int input_kb_shift(void)   { return s_kbshift; }
int32_t input_mouse_pos(void) { return (int32_t)((uint32_t)s_mx << 16 | (uint16_t)s_my); }
int input_mouse_btn(void)  { return s_btn | (s_click ? 2 : 0); }

int input_mouse_take(void)
{
	int c = s_click;

	s_click = 0;
	return c;
}

void input_init(int w, int h)
{
	union REGS r;

	s_scr_w = w > 0 ? w : GW;
	s_scr_h = h > 0 ? h : GH;
	s_mx = s_scr_w / 2;
	s_my = s_scr_h / 2;
	memset(&r, 0, sizeof r);
	r.w.ax = 0x0000;			/* reset: is there a driver? */
	int386(0x33, &r, &r);
	s_mouse = r.w.ax == 0xffff;
	if (!s_mouse)
		return;
	memset(&r, 0, sizeof r);		/* the range: the game's pixels */
	r.w.ax = 0x0007; r.w.cx = 0; r.w.dx = (unsigned short)(s_scr_w - 1);
	int386(0x33, &r, &r);
	memset(&r, 0, sizeof r);
	r.w.ax = 0x0008; r.w.cx = 0; r.w.dx = (unsigned short)(s_scr_h - 1);
	int386(0x33, &r, &r);
	memset(&r, 0, sizeof r);
	r.w.ax = 0x0004; r.w.cx = (unsigned short)s_mx; r.w.dx = (unsigned short)s_my;
	int386(0x33, &r, &r);
}
