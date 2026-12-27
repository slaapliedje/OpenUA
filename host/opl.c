/*
 * uavm: AdLib music, the DOS release's own FM arrangement (ADDQ1-3.XMI with
 * the INSTR.AD timbre bank), for the guest's player (platform/vm/
 * midi_out_vm.c, sound.cfg music=adlib).
 *
 * The guest hands over the bank once and each song's XMIDI file whole; the
 * song is played here, ahead of time, through adlconvert's model of the AIL
 * 2.x Ad Lib driver (third_party/adlconvert: ADLIB.ADV's voice allocation,
 * levels and pitches, checked write for write against the decompiled
 * driver), into a list of timed OPL2 register writes. Those go out as they
 * fall due, looping as the guest's other music does:
 *
 *   DOS      the card's FM chip at 388h (UAVM_OPL=hex for another base),
 *            from opl_pump(), on the host clock.
 *   others   Nuked OPL3 (adlconvert's copy), mixed into the guest's sound
 *            as it is queued (opl_mix), on the sound's own clock.
 *
 * UAVM_OPLLOG=file writes "ms reg value" per write sent (kept in memory,
 * written at the end), to check the
 * writes against `adlconvert` on the same song.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "uavm.h"
#include "gtl.h"
#include "xmidi.h"
#include "stream.h"

#ifdef __DOS__
#include <conio.h>
#else
#include "opl3.h"
#endif

static struct adl_gtl    s_bank;
static int               s_have_bank;
static struct adl_stream s_song;
static int               s_have_song, s_muted;
static size_t            s_next;	/* the next write */
static uint64_t          s_base_us;	/* song time 0 on the clock below */
static uint8_t           s_shadow[256];
static FILE             *s_log;
static unsigned long     s_writes, s_loops;

#ifdef __DOS__
static unsigned s_port;
static uint32_t s_t0_ms;

static void chip_write(uint8_t reg, uint8_t val)
{
	int i;

	outp(s_port, reg);
	for (i = 0; i < 6; i++)			/* 3.3 us after the address */
		(void)inp(s_port);
	outp(s_port + 1, val);
	for (i = 0; i < 35; i++)		/* 23 us after the data */
		(void)inp(s_port);
}

/* AdLib's own test: timer 1 runs out and sets the status's top bits. */
static int chip_detect(void)
{
	unsigned s1, s2;
	int i;

	chip_write(4, 0x60);
	chip_write(4, 0x80);
	s1 = inp(s_port);
	chip_write(2, 0xff);
	chip_write(4, 0x21);
	/* 80 us: wait for the flags, in port reads (host_ms is cached). A
	 * read is about a microsecond on an ISA bus but far less under an
	 * emulator, so poll, with a bound for a port with no chip behind it. */
	for (i = 0; i < 100000; i++)
		if (((s2 = inp(s_port)) & 0xe0) == 0xc0)
			break;
	chip_write(4, 0x60);
	chip_write(4, 0x80);
	return (s1 & 0xe0) == 0 && (s2 & 0xe0) == 0xc0;
}

static uint64_t now_us(void)
{
	return (uint64_t)(host_ms() - s_t0_ms) * 1000;
}
#else
static opl3_chip s_chip;
static int       s_rate;
static uint64_t  s_frames;		/* frames mixed since the open */

/* the chip is made at the sound's rate, on its first frames */
static void chip_write(uint8_t reg, uint8_t val)
{
	if (s_rate)
		OPL3_WriteReg(&s_chip, reg, val);
}

static uint64_t now_us(void)
{
	return s_rate ? s_frames * 1000000 / (uint64_t)s_rate : 0;
}
#endif

/* The log is kept in memory and written when it fills or at the end: a
 * write per line to a CF card made the card's own pauses into late notes. */
#define LOG_MAX 131072
struct log_ent { uint32_t ms; uint8_t reg, val; };
static struct log_ent *s_logbuf;
static unsigned        s_logn;

static void log_flush(void)
{
	unsigned i;
	for (i = 0; i < s_logn; i++)
		fprintf(s_log, "%lu %02x %02x\n", (unsigned long)s_logbuf[i].ms,
			s_logbuf[i].reg, s_logbuf[i].val);
	s_logn = 0;
}

static void log_add(uint8_t reg, uint8_t val)
{
	if (s_logbuf == NULL) {
		fprintf(s_log, "%lu %02x %02x\n", (unsigned long)(now_us() / 1000), reg, val);
		return;
	}
	if (s_logn == LOG_MAX)
		log_flush();
	s_logbuf[s_logn].ms = (uint32_t)(now_us() / 1000);
	s_logbuf[s_logn].reg = reg;
	s_logbuf[s_logn].val = val;
	s_logn++;
}

static void out(uint8_t reg, uint8_t val)
{
	s_shadow[reg] = val;
	if (s_muted)
		return;
	chip_write(reg, val);
	s_writes++;
	if (s_log != NULL)
		log_add(reg, val);
}

/* every voice's key off; what is releasing dies away */
static void keys_off(void)
{
	int ch;

	for (ch = 0; ch < 9; ch++)
		chip_write((uint8_t)(0xb0 + ch), (uint8_t)(s_shadow[0xb0 + ch] & ~0x20));
}

long opl_open(uint32_t bank, uint32_t len)
{
	char err[160];

	if (s_have_bank)
		return 1;
	if (getenv("UAVM_NOSOUND") != NULL || len == 0 || !in_ram(bank, len))
		return 0;
#ifdef __DOS__
	s_port = getenv("UAVM_OPL") ? (unsigned)strtoul(getenv("UAVM_OPL"), NULL, 16) : 0x388;
	if (s_port == 0 || !chip_detect()) {
		fprintf(stderr, "uavm: no AdLib FM chip at %X\n", s_port);
		return 0;
	}
	fprintf(stderr, "uavm: AdLib music on the FM chip at %X\n", s_port);
	s_t0_ms = host_ms();
#endif
	if (!adl_gtl_parse(g_ram + bank, len, &s_bank, err, sizeof err)) {
		fprintf(stderr, "uavm: AdLib bank: %s\n", err);
		adl_gtl_free(&s_bank);
		return 0;
	}
	s_have_bank = 1;
#ifndef __DOS__
	fprintf(stderr, "uavm: AdLib music on an emulated FM chip (Nuked OPL3)\n");
#endif
	if (getenv("UAVM_OPLLOG") != NULL)
		if ((s_log = fopen(getenv("UAVM_OPLLOG"), "w")) != NULL)
			s_logbuf = malloc(LOG_MAX * sizeof *s_logbuf);
#ifdef __DOS__
	return 1;
#else
	return 2;		/* the music rides on the guest's sound: keep it coming */
#endif
}

int opl_busy(void)
{
	return s_have_song && !s_muted;
}

void opl_stop(void)
{
	if (!s_have_song)
		return;
	keys_off();
	adl_stream_free(&s_song);
	s_have_song = 0;
}

long opl_song(uint32_t xmi, uint32_t len)
{
	struct adl_xmi xm;
	struct adl_xmi_options opt;
	struct adl_xmi_report rep;
	char err[160];
	int ok;

	opl_stop();
	if (!s_have_bank || len == 0 || !in_ram(xmi, len))
		return -1;
	memset(&xm, 0, sizeof xm);
	if (!adl_xmi_parse(g_ram + xmi, len, &xm, err, sizeof err) || xm.count == 0) {
		fprintf(stderr, "uavm: AdLib song: %s\n", err);
		adl_xmi_free(&xm);
		return -1;
	}
	memset(&opt, 0, sizeof opt);
	opt.loops = 1;
	opt.build = ADL_AIL_LATER;
	memset(&rep, 0, sizeof rep);
	ok = adl_xmi_play(&xm.songs[0], &s_bank, &opt, &s_song, &rep, err, sizeof err);
	adl_xmi_free(&xm);
	if (!ok || s_song.count == 0) {
		fprintf(stderr, "uavm: AdLib song: %s\n", ok ? "no writes" : err);
		adl_stream_free(&s_song);
		return -1;
	}
	s_have_song = 1;
	s_next = 0;
	s_base_us = now_us();
	return 0;
}

void opl_mute(int muted)
{
	int r;

	if (muted == s_muted)
		return;
	if (muted) {
		keys_off();
		s_muted = 1;
		return;
	}
	s_muted = 0;
	/* the registers the song set meanwhile, its notes keyed off */
	for (r = 0x20; r < 0x100; r++) {
		uint8_t v = s_shadow[r];
		if (r >= 0xb0 && r <= 0xb8)
			v &= ~0x20;
		chip_write((uint8_t)r, v);
	}
}

/* the writes due by song time t, looping at the end */
static void play_to(uint64_t now)
{
	if (!s_have_song)
		return;
	for (;;) {
		uint64_t t = now - s_base_us;
		uint64_t end = s_song.loop_end ? s_song.loop_end : s_song.length;

		while (s_next < s_song.count && s_song.writes[s_next].time <= t
		       && s_song.writes[s_next].time <= end) {
			const struct adl_write *w = &s_song.writes[s_next++];
			if (w->reg < 0x100)
				out((uint8_t)w->reg, w->value);
		}
		if (t < end || end == 0)
			return;
		/* past the end: back to the loop's start, or the song's */
		s_loops++;
		if (s_song.loop_end) {
			uint64_t ls = s_song.loop_start;
			s_base_us += s_song.loop_end - ls;
			for (s_next = 0; s_next < s_song.count && s_song.writes[s_next].time < ls; s_next++)
				;
		} else {
			s_base_us += s_song.length;
			s_next = 0;
		}
	}
}

void opl_pump(void)
{
#ifdef __DOS__
	if (s_have_bank)
		play_to(now_us());
#endif
}

#ifndef __DOS__
/* The guest's signed 8-bit frames, the chip's music added in. */
void opl_mix(int8_t *s, uint32_t frames, int channels, int rate)
{
	uint32_t i;

	if (!s_have_bank)
		return;
	if (s_rate != rate) {
		int r;

		OPL3_Reset(&s_chip, (uint32_t)rate);
		s_rate = rate;
		s_frames = 0;
		s_base_us = 0;
		s_next = 0;
		for (r = 1; r < 0x100; r++)	/* what was written before it */
			OPL3_WriteReg(&s_chip, (uint16_t)r, s_shadow[r]);
	}
	for (i = 0; i < frames; i++) {
		int16_t b[2];
		int c;

		play_to(now_us());
		OPL3_GenerateResampled(&s_chip, b);
		s_frames++;
		for (c = 0; c < channels; c++) {
			int v = s[i * channels + c] + (b[c & 1] >> 7);
			s[i * channels + c] = (int8_t)(v > 127 ? 127 : v < -128 ? -128 : v);
		}
	}
}
#endif

void opl_close(void)
{
	if (s_have_song)
		opl_stop();
	if (s_have_bank) {
		int ch;
		for (ch = 0; ch < 9; ch++)
			chip_write((uint8_t)(0xb0 + ch), 0);
		adl_gtl_free(&s_bank);
		s_have_bank = 0;
	}
	if (s_log != NULL) {
		if (s_logbuf != NULL)
			log_flush();
		fclose(s_log);
	}
	s_log = NULL;
	free(s_logbuf);
	s_logbuf = NULL;
}

void opl_stats(FILE *f)
{
	if (s_have_bank)
		fprintf(f, "adlib: writes %lu, loops %lu\n", s_writes, s_loops);
}
