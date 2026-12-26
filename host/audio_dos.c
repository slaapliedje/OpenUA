/*
 * uavm audio on DOS (ADR-0029): a Sound Blaster, by DMA, with no
 * interrupt handler.
 *
 * The guest renders signed 8-bit stereo at the rate this open answers
 * (platform/vm/sound_vm.c) and keeps about 200 ms queued. Here that goes
 * into a DMA buffer the card plays round and round (auto-init); where it
 * is playing is read from the DMA controller's count, and every write and
 * every queue query also catches up with it, acknowledges the card, and
 * lays silence ahead of the sound so that a dry queue is quiet, not a
 * repeat of old sound. The card's interrupt is masked at the PIC.
 *
 * DSP 4 (SB16): signed 8-bit stereo at the guest's own rate. Older DSPs:
 * the stereo mixed to mono, unsigned, at the nearest rate a time constant
 * gives (about 22 kHz). The card is BLASTER's (A220 I5 D1 if unset); only
 * the 8-bit DMA channels 0, 1 and 3 are used. UAVM_NOSOUND=1 runs silent.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <conio.h>
#include <i86.h>

#include "uavm.h"

#define RING	16384			/* card bytes in the loop */

static int      s_base, s_irq = 5, s_dma = 1, s_sb16, s_open;
static uint8_t *s_ring;			/* below 1 MB, not across 64 KB */
static uint32_t s_ring_lin;
static uint32_t s_rate;
static uint32_t s_wp;			/* write position in the ring */
static uint32_t s_pp;			/* last play position read */
static uint64_t s_written, s_played;	/* card bytes, since the open */
static uint64_t s_silent;		/* silence laid up to here (>= s_written) */
static uint32_t s_poll_ms;		/* when catch_up last read the card */
static uint64_t s_offered, s_dropped, s_dry, s_queries, s_jumps;	/* UAVM_STATS */
static uint64_t s_underruns;		/* ran dry with sound still to come */
static uint32_t s_ur_ms[24];		/* when the first 24 happened */
static uint32_t s_last_write_ms, s_gap_max, s_gap_at;	/* longest gap between writes */
#define NSTALL 64
static uint32_t s_stall_pc[NSTALL], s_stall_n[NSTALL];	/* UAVM_STALLPC */

/* Between CPU slices: while no sound has been written for 150 ms, count
 * where the guest is (UAVM_STALLPC=1). */
void audio_stall_sample(uint32_t pc)
{
	static int on = -1;
	unsigned i;

	if (on < 0)
		on = getenv("UAVM_STALLPC") != NULL;
	if (!on || !s_open || s_last_write_ms == 0 || host_ms() - s_last_write_ms < 150)
		return;
	for (i = 0; i < NSTALL; i++) {
		if (s_stall_n[i] == 0 || s_stall_pc[i] == pc) {
			s_stall_pc[i] = pc;
			s_stall_n[i]++;
			return;
		}
	}
}
static uint64_t s_silent_from;		/* s_written when the queue last stood empty */
static int      s_pic_was;

static const int k_dma_addr[4]  = { 0x00, 0x02, 0x04, 0x06 };
static const int k_dma_count[4] = { 0x01, 0x03, 0x05, 0x07 };
static const int k_dma_page[4]  = { 0x87, 0x83, 0x81, 0x82 };

static int dsp_write(int v)
{
	long n;

	for (n = 0; n < 100000; n++)
		if (!(inp(s_base + 0xc) & 0x80)) {
			outp(s_base + 0xc, v);
			return 0;
		}
	return -1;
}

static int dsp_read(void)
{
	long n;

	for (n = 0; n < 100000; n++)
		if (inp(s_base + 0xe) & 0x80)
			return inp(s_base + 0xa);
	return -1;
}

static int dsp_reset(void)
{
	int i;

	outp(s_base + 6, 1);
	for (i = 0; i < 32; i++)		/* at least 3 us */
		(void)inp(s_base + 6);
	outp(s_base + 6, 0);
	for (i = 0; i < 64; i++)
		if (dsp_read() == 0xaa)
			return 0;
	return -1;
}

static void blaster_env(void)
{
	const char *b = getenv("BLASTER");

	s_base = 0x220;
	for (; b != NULL && *b; b++) {
		switch (*b) {
		case 'A': case 'a': s_base = (int)strtol(b + 1, NULL, 16); break;
		case 'I': case 'i': s_irq = atoi(b + 1); break;
		case 'D': case 'd': s_dma = atoi(b + 1); break;
		default: break;
		}
	}
}

/* A DOS memory block (DPMI 0x0100): conventional memory, which the
 * 8237 can reach; twice the ring so a 64 KB page holds the ring whole. */
static int ring_alloc(void)
{
	union REGS r;
	uint32_t lin;

	memset(&r, 0, sizeof r);
	r.w.ax = 0x0100;
	r.w.bx = (unsigned short)((RING * 2 + 15) / 16);
	int386(0x31, &r, &r);
	if (r.x.cflag)
		return -1;
	lin = (uint32_t)r.w.ax << 4;
	if ((lin & 0xffff) + RING > 0x10000)
		lin = (lin + 0xffff) & ~0xffffu;
	s_ring_lin = lin;
	s_ring = (uint8_t *)lin;		/* DOS/32A maps the first MB 1:1 */
	return 0;
}

static void dma_start(void)
{
	int ch = s_dma;

	outp(0x0a, 4 | ch);			/* mask */
	outp(0x0c, 0);				/* the flip-flop */
	outp(0x0b, 0x58 | ch);			/* single, auto-init, memory -> card */
	outp(k_dma_addr[ch], s_ring_lin & 0xff);
	outp(k_dma_addr[ch], (s_ring_lin >> 8) & 0xff);
	outp(k_dma_page[ch], (s_ring_lin >> 16) & 0xff);
	outp(0x0c, 0);
	outp(k_dma_count[ch], (RING - 1) & 0xff);
	outp(k_dma_count[ch], ((RING - 1) >> 8) & 0xff);
	outp(0x0a, ch);				/* unmask */
}

/* Where the card is in the ring: the count left, read twice to catch
 * a carry between the two bytes. */
static uint32_t dma_pos(void)
{
	unsigned a, b;
	int n;

	for (n = 0; n < 4; n++) {
		_disable();
		outp(0x0c, 0);
		a = inp(k_dma_count[s_dma]);
		a |= (unsigned)inp(k_dma_count[s_dma]) << 8;
		outp(0x0c, 0);
		b = inp(k_dma_count[s_dma]);
		b |= (unsigned)inp(k_dma_count[s_dma]) << 8;
		_enable();
		if (a - b < 8 || b - a < 8)
			break;
	}
	return (uint32_t)(RING - 1 - (b & 0xffff)) % RING;
}

/* Card bytes a second. */
static uint32_t bytes_per_s(void)
{
	return s_sb16 ? s_rate * 2u : s_rate;
}

/* Catch up with the card: count what it has played, acknowledge it, and
 * if the queue ran dry, start again at the play position. Then keep the
 * whole free part of the ring silent, so that a queue left dry (the
 * guest stops writing, and asking, once nothing is audible) plays
 * silence and never the ring's old sound round and round. Run from the
 * host's main loop as well as from every write and query
 * (audio_poll), so it never stops while the card plays. */
static void catch_up(void)
{
	uint32_t pp, now = host_ms(), delta;
	uint64_t end, a;

	pp = dma_pos();
	delta = (pp - s_pp + RING) % RING;
	/* A gap the card could have gone round the ring in: count whole rings
	 * by the clock. Only past a ring's play time, and only when the clock
	 * says three quarters of a ring more than the card's count: a clock
	 * that runs in bursts (BIOS ticks delivered late, as under TOS/x86's
	 * DOS layer) must not pass for a wrap, which would take the queued
	 * sound for played and lay silence over it. */
	if (s_poll_ms != 0
	    && (uint64_t)(uint32_t)(now - s_poll_ms) * bytes_per_s() >= (uint64_t)RING * 1000u) {
		uint64_t by_clock = (uint64_t)(now - s_poll_ms) * bytes_per_s() / 1000u;

		if (by_clock > delta) {
			uint32_t k = (uint32_t)(((by_clock - delta) + RING / 4) / RING);
			delta += k * RING;
			s_jumps += k;
		}
	}
	s_poll_ms = now;
	s_played += delta;
	s_pp = pp;
	(void)inp(s_base + 0xe);		/* 8-bit acknowledge */
	if (s_written < s_played) {		/* ran dry */
		s_dry++;
		if (s_written > s_silent_from) {	/* with sound queued: an underrun */
			if (s_underruns < 24)
				s_ur_ms[s_underruns] = now;
			s_underruns++;
		}
		s_written = s_played;
		s_wp = pp;
	}
	if (s_silent < s_written)
		s_silent = s_written;
	if (s_written == s_played)
		s_silent_from = s_written;	/* the next underrun counts from here */
	end = s_played + RING - 64;		/* never onto what the card is reading */
	for (a = s_silent; a < end; a++)
		s_ring[(uint32_t)a & (RING - 1)] = s_sb16 ? 0x00 : 0x80;	/* RING: a power of 2 */
	if (end > s_silent)
		s_silent = end;
}

void audio_stats(FILE *f)
{
	fprintf(f, "audio: offered %lu, dropped %lu, played %lu card bytes, "
	        "%lu dry, %lu underruns, %lu queries, %lu clock jumps\n",
	        (unsigned long)s_offered, (unsigned long)s_dropped, (unsigned long)s_played,
	        (unsigned long)s_dry, (unsigned long)s_underruns,
	        (unsigned long)s_queries, (unsigned long)s_jumps);
	{
		unsigned i;

		fprintf(f, "audio: underruns at ms:");
		for (i = 0; i < s_underruns && i < 24; i++)
			fprintf(f, " %lu", (unsigned long)s_ur_ms[i]);
		fprintf(f, "\naudio: longest gap between writes %lu ms, ending at %lu ms\n",
		        (unsigned long)s_gap_max, (unsigned long)s_gap_at);
		for (i = 0; i < NSTALL && s_stall_n[i]; i++)
			fprintf(f, "stallpc %08lx %lu\n", (unsigned long)s_stall_pc[i],
			        (unsigned long)s_stall_n[i]);
	}
}

void audio_poll(void)
{
	/* Once a BIOS tick (55 ms; the ring is 327 ms): catch_up reads ports,
	 * and this runs on every host call. The tick is read from memory, so
	 * it also moves during a long file read, where host_ms, which follows
	 * the guest's cycles, stands still. The guest's own writes and
	 * queries catch up every time. */
	static uint32_t last;
	uint32_t tick = *(volatile uint32_t *)0x46c;

	if (!s_open || tick == last)
		return;
	last = tick;
	catch_up();
}

long audio_open(int rate, int channels)
{
	int major, minor;

	if (s_open || getenv("UAVM_NOSOUND") != NULL)
		return 0;
	if (rate < 4000 || rate > 44100 || channels != 2)
		return 0;
	blaster_env();
	if ((s_dma != 0 && s_dma != 1 && s_dma != 3) || s_irq < 2 || s_irq > 7)
		return 0;
	if (dsp_reset() != 0)
		return 0;
	if (dsp_write(0xe1) != 0)
		return 0;
	major = dsp_read();
	minor = dsp_read();
	if (major < 2)
		return 0;			/* 1.x has no auto-init */
	(void)minor;
	if (ring_alloc() != 0)
		return 0;
	s_sb16 = major >= 4;
	memset(s_ring, s_sb16 ? 0x00 : 0x80, RING);

	s_pic_was = inp(0x21);			/* no handler: mask its interrupt */
	outp(0x21, s_pic_was | 1 << s_irq);

	dma_start();
	(void)dsp_write(0xd1);			/* speaker on */
	if (s_sb16) {
		s_rate = (uint32_t)rate;
		(void)dsp_write(0x41);		/* output rate */
		(void)dsp_write((int)(s_rate >> 8) & 0xff);
		(void)dsp_write((int)s_rate & 0xff);
		(void)dsp_write(0xc6);		/* 8-bit, auto-init, FIFO */
		(void)dsp_write(0x30);		/* stereo, signed */
		(void)dsp_write((RING / 2 - 1) & 0xff);
		(void)dsp_write(((RING / 2 - 1) >> 8) & 0xff);
	} else {
		int tc = 256 - 1000000 / 22050;

		s_rate = 1000000u / (uint32_t)(256 - tc);
		(void)dsp_write(0x40);
		(void)dsp_write(tc);
		(void)dsp_write(0x48);		/* the block: half the ring */
		(void)dsp_write((RING / 2 - 1) & 0xff);
		(void)dsp_write(((RING / 2 - 1) >> 8) & 0xff);
		(void)dsp_write(0x1c);		/* 8-bit auto-init */
	}
	s_wp = s_pp = 0;
	s_written = s_played = s_silent = s_silent_from = 0;
	s_poll_ms = 0;
	s_open = 1;
	atexit(audio_close);
	return (long)s_rate;
}

void audio_write(uint32_t guest, uint32_t bytes)
{
	uint32_t i, room, n;
	const uint8_t *src;

	if (!s_open || bytes == 0 || !in_ram(guest, bytes))
		return;
	src = g_ram + guest;
	s_offered += bytes;
	{
		uint32_t now = host_ms();

		if (s_last_write_ms != 0 && now - s_last_write_ms > s_gap_max) {
			s_gap_max = now - s_last_write_ms;
			s_gap_at = now;
		}
		s_last_write_ms = now;
	}
	catch_up();
	room = RING - (uint32_t)(s_written - s_played) - 64;	/* never onto the card */
	if ((int32_t)room <= 0) {
		s_dropped += bytes;
		return;
	}
	if (s_sb16) {
		n = bytes & ~1u;
		if (n > room)
			n = room & ~1u;
		for (i = 0; i < n; i++)
			s_ring[(s_wp + i) % RING] = src[i];
	} else {
		n = bytes / 2;			/* one mono byte a stereo frame */
		if (n > room)
			n = room;
		for (i = 0; i < n; i++) {
			int m = ((int)(int8_t)src[2 * i] + (int)(int8_t)src[2 * i + 1]) / 2;
			s_ring[(s_wp + i) % RING] = (uint8_t)(m + 128);
		}
	}
	s_dropped += bytes - (s_sb16 ? n : n * 2);
	s_wp = (s_wp + n) % RING;
	s_written += n;
	catch_up();
}

/* Guest bytes not yet played. */
long audio_queued(void)
{
	long q;

	if (!s_open)
		return 0;
	s_queries++;
	catch_up();
	q = (long)(s_written - s_played);
	return s_sb16 ? q : q * 2;
}

void audio_close(void)
{
	if (!s_open)
		return;
	if (getenv("UAVM_RINGDUMP") != NULL) {	/* the loop as the card last had it */
		FILE *f = fopen(getenv("UAVM_RINGDUMP"), "wb");
		if (f != NULL) {
			catch_up();
			fwrite(s_ring, 1, RING, f);
			fclose(f);
		}
	}
	s_open = 0;
	(void)dsp_write(s_sb16 ? 0xda : 0xd0);	/* end auto-init / halt */
	(void)dsp_write(0xd3);			/* speaker off */
	outp(0x0a, 4 | s_dma);
	(void)dsp_reset();
	outp(0x21, s_pic_was);
}
