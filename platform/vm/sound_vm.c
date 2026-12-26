/*
 * VM sound (ADR-0027): the shared mixer (platform/sound_mix.c: FRUA's
 * four-tone music, the swMode tone, one effect on top) rendered here in
 * the guest and handed to the host's audio queue, which plays signed
 * 8-bit stereo frames at the rate it was opened with and plays silence
 * when it runs dry. The design is the X11 port's (platform/unix/
 * sound_unix.c): nothing interrupts the guest, so the engine's VBL task
 * runs once per 60 Hz tick that has passed whenever the engine asks for
 * the time or its input (vm_vbl_poll), and while something is audible
 * the sequencer runs once per tick of sound rendered, so the music is
 * clocked by the samples, not by the wall clock.
 *
 * Without host audio (VM_AUDIO_OPEN answers 0) the game runs silent and
 * the VBL task still runs by the clock.
 */
#ifdef FRUA_VM

#include <stddef.h>

#include "plat_sound.h"
#include "plat_midi.h"
#include "sound_mix.h"
#include "vmcall.h"

#define RATE		25033		/* the STe/TT rate the Atari builds use */
#define LEAD_MS		200		/* how far ahead of the play position */
#define CHUNK		4096		/* the most rendered per write */
#define HIGHPASS_HZ	50		/* FRUA's bass reaches ~26 Hz: cut it */

static void (*s_vbl_hook)(void);
static unsigned long s_vbl_tick;	/* ticks the clock-driven VBL has run */
static unsigned long s_seq_tick;	/* ticks the sequencer has run */
static long s_tick_frac;		/* 60ths of a frame owed */
static int s_open;
static volatile int s_in_vbl;
static signed char s_buf[CHUNK];

static unsigned long ticks_now(void)
{
	return (unsigned long)vmcall0(VM_TICKS);
}

/* One tick of the engine's sound task (the sequencer). */
static void run_seq(void)
{
	s_seq_tick++;
	if (s_vbl_hook != NULL)
		s_vbl_hook();
}

static void put(long bytes)
{
	mix_highpass_stereo((char *)s_buf, bytes / 2);
	vmcall2(VM_AUDIO_WRITE, s_buf, bytes);
}

/* Queue sound up to the lead, one tick at a time with the sequencer run
 * between ticks: it rewrites the voices once a tick and the mixer plays
 * whatever they hold. */
static int refill(void)
{
	long want, q, got = 0;
	int ticks = 0;

	if (!s_open || !mix_audible())
		return 0;
	want = (long)mix_hz * 2 * LEAD_MS / 1000;
	q = vmcall0(VM_AUDIO_QUEUED);
	while (q + got < want && mix_audible()) {
		long n = mix_hz / 60;

		s_tick_frac += mix_hz % 60;
		if (s_tick_frac >= 60) {
			s_tick_frac -= 60;
			n++;
		}
		if (got + n * 2 > CHUNK) {
			put(got);
			q += got;
			got = 0;
		}
		mix_render_stereo((char *)s_buf + got, n);
		got += n * 2;
		run_seq();
		ticks++;
	}
	if (got > 0)
		put(got);
	return ticks;
}

/* One VBL per tick since the last call; a long stall is not replayed in a
 * burst beyond 4. Not re-entered. While nothing is audible the sequencer
 * runs by the clock (it is what starts the voices), never while it is
 * still ahead from rendering. */
void vm_vbl_poll(void)
{
	unsigned long now;
	int n = 0;

	if (s_in_vbl)
		return;
	s_in_vbl = 1;
	now = ticks_now();
	(void)refill();
	if (s_vbl_tick + 4 < now)
		s_vbl_tick = now - 4;
	if (s_seq_tick + 4 < now)
		s_seq_tick = now - 4;
	while (s_vbl_tick < now && n++ < 4) {
		s_vbl_tick++;
		if (s_seq_tick < s_vbl_tick && !(s_open && mix_audible()))
			run_seq();
	}
	(void)refill();			/* a voice the task just started */
	s_in_vbl = 0;
}

/* From every engine function (boot.c's PROBE): a poll once 10 ms have
 * passed, so a long stretch of engine work still feeds the queue. By the
 * clock, not by calls: every 256th call let a title picture (jt1171 once
 * a row, 200 rows) draw from start to end without one, 433 ms on a slow
 * DOS PC, longer than the queue's lead. _hz_200 is served by uavm from
 * its clock on a plain memory read, no host call. */
void plat_probe_poll(const char *name)
{
	static unsigned long last;
	unsigned long now = *(volatile unsigned long *)0x4ba;

	(void)name;
	if (now - last >= 2) {
		last = now;
		vm_vbl_poll();
	}
}

int plat_sound_init(void)
{
	long hz;

	s_vbl_tick = s_seq_tick = ticks_now();
	hz = vmcall2(VM_AUDIO_OPEN, RATE, 2);
	if (hz <= 0)
		return 1;			/* no sound: the shim continues silent */
	mix_hz = (int)hz;
	mix_reset_phases();
	mix_set_highpass(HIGHPASS_HZ);
	s_open = 1;
	return 0;
}

void plat_sound_shutdown(void)
{
	s_vbl_hook = NULL;
	mix_set_record(NULL);
	mix_effect_stop();
	mix_tone_off();
	s_open = 0;
}

int plat_sound_play_mono8(const signed char *samples, long count, int rate_hz)
{
	if (!s_open || samples == NULL || count <= 0 || rate_hz <= 0)
		return 0;			/* silent: "played", over at once */
	mix_effect(samples, count, rate_hz);
	return 0;
}

void plat_sound_stop(void)
{
	mix_effect_stop();
}

/* The engine waits for an effect by spinning on this (l7ee0), and the
 * mixer moves only when something polls: so the wait polls, or an effect
 * longer than the lead never ends. */
int plat_sound_playing(void)
{
	if (!(s_open))
		return 0;
	vm_vbl_poll();
	return mix_effect_playing();
}

int plat_sound_synth_start(const void *ftsoundrec)
{
	if (ftsoundrec == NULL)
		return -1;
	mix_set_record(ftsoundrec);		/* LIVE: the sequencer rewrites it */
	return 0;
}

void plat_sound_synth_stop(void)
{
	mix_set_record(NULL);
}

void plat_sound_tone(int count, int amp, int duration_ticks)
{
	if (!s_open) {
		mix_tone_off();
		return;
	}
	mix_tone(count, amp, duration_ticks);
}

void plat_sound_vbl(void)
{
	vm_vbl_poll();
}

void plat_sound_set_vbl_hook(void (*fn)(void))
{
	s_vbl_hook = fn;
}

/* No MIDI port. */
int  plat_midi_init(void) { return 0; }
int  plat_midi_enabled(void) { return 0; }
int  plat_midi_song(const unsigned char *xmi, long len) { (void)xmi; (void)len; return 0; }
void plat_midi_stop(void) { }
void plat_midi_mute(int muted) { (void)muted; }
int  plat_midi_playing(void) { return 0; }
void plat_midi_vbl(unsigned long hz200) { (void)hz200; }
void plat_midi_poll(void) { }
void plat_midi_shutdown(void) { }

#endif /* FRUA_VM */
