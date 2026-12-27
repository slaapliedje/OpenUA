/*
 * Mac sound (ADR-0028): the shared mixer (platform/sound_mix.c) rendered
 * here, 8-bit mono at the Mac's own 22254.54 Hz, and played through a
 * Sound Manager sampledSynth channel. A ring of NBUF short buffers: each
 * goes in as a bufferCmd and a callBackCmd, the callback (interrupt time)
 * counts it done, and the poll renders and queues the next as one comes
 * free. The engine's VBL task (the sequencer) runs once per tick of
 * sound rendered, as on the VM (platform/vm/sound_vm.c); while nothing is
 * audible it runs by TickCount from the input and time polls.
 *
 * Only this file and the other platform/mac files include Apple's headers.
 */
#ifdef FRUA_MAC

#include <stddef.h>
#include <string.h>
#include <Multiverse.h>

#include "plat_sound.h"
#include "plat_midi.h"
#include "sound_mix.h"
#include "mac_tb.h"
#include "dbglog.h"

#define MAC_HZ		22254		/* rate22khz, the Mac's own rate */
#define MAC_RATE22	0x56EE8BA3UL	/* the same as a Fixed */
#define MAC_INITMONO	0x0080
#define NBUF		4
#define BUFN		1024		/* ~46 ms a buffer, ~184 ms ahead */
#define HIGHPASS_HZ	50		/* FRUA's bass reaches ~26 Hz: cut it */

static void (*s_vbl_hook)(void);
static unsigned long s_vbl_tick;	/* ticks the clock-driven VBL has run */
static unsigned long s_seq_tick;	/* ticks the sequencer has run */
static long s_tick_left;		/* samples left in this tick */
static long s_tick_frac;		/* 60ths of a sample owed */
static int s_open;
static volatile int s_in_vbl;

static SndChannelPtr s_chan;
static SoundHeader s_hdr[NBUF];
static unsigned char s_pcm[NBUF][BUFN];
static int s_next;			/* the ring slot to fill next */
static int s_queued;			/* buffers handed to the channel */
static volatile long s_done;		/* buffers it has finished (callback) */
static long s_taken;			/* s_done already counted back */

static unsigned long ticks_now(void)
{
	return TickCount();
}

/* One tick of the engine's sound task (the sequencer). */
static void run_seq(void)
{
	s_seq_tick++;
	if (s_vbl_hook != NULL)
		s_vbl_hook();
}

/* Interrupt time: one buffer played out. Touches nothing but a counter. */
static pascal void snd_done(SndChannelPtr chan, SndCommand *cmd)
{
	(void)chan;
	(void)cmd;
	s_done++;
}

static long tick_len(void)
{
	long n = MAC_HZ / 60;

	s_tick_frac += MAC_HZ % 60;
	if (s_tick_frac >= 60) {
		s_tick_frac -= 60;
		n++;
	}
	return n;
}

/* Render one buffer, the sequencer run at each tick boundary inside it
 * (it rewrites the voices once a tick and the mixer plays what they hold),
 * as unsigned 8-bit, and queue it. */
static void queue_one(void)
{
	unsigned char *buf = s_pcm[s_next];
	SoundHeader *h = &s_hdr[s_next];
	SndCommand c;
	long got = 0, i;

	while (got < BUFN) {
		long n;

		if (s_tick_left <= 0)
			s_tick_left = tick_len();
		n = s_tick_left;
		if (n > BUFN - got)
			n = BUFN - got;
		mix_render((char *)buf + got, n);
		got += n;
		s_tick_left -= n;
		if (s_tick_left == 0)
			run_seq();
	}
	mix_highpass((char *)buf, BUFN);
	for (i = 0; i < BUFN; i++)
		buf[i] ^= 0x80;			/* signed -> offset binary */

	memset(h, 0, sizeof *h);
	h->samplePtr = (Ptr)buf;
	h->length = BUFN;
	h->sampleRate = (Fixed)MAC_RATE22;
	h->encode = stdSH;
	h->baseFrequency = 60;
	c.cmd = bufferCmd;
	c.param1 = 0;
	c.param2 = (long)h;
	if (SndDoCommand(s_chan, &c, true) != noErr)
		return;
	c.cmd = callBackCmd;
	c.param1 = 0;
	c.param2 = 0;
	(void)SndDoCommand(s_chan, &c, true);
	s_queued++;
	s_next = (s_next + 1) % NBUF;
}

/* Count back the buffers played and fill the free ones. Returns how many
 * were queued. Nothing is queued while nothing is audible: the ring runs
 * dry and the clock drives the sequencer. */
static int refill(void)
{
	long done = s_done;
	int n = 0;

	s_queued -= (int)(done - s_taken);
	s_taken = done;
	if (s_queued < 0)
		s_queued = 0;
	if (!s_open)
		return 0;
	while (s_queued < NBUF && mix_audible()) {
		queue_one();
		n++;
	}
	return n;
}

/* One VBL per tick since the last call; a long stall is not replayed in a
 * burst beyond 4. Not re-entered. While nothing is audible the sequencer
 * runs by the clock (it is what starts the voices), never while it is
 * still ahead from rendering. */
void mac_vbl_poll(void)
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
		if (s_seq_tick < s_vbl_tick && !(s_open && s_queued > 0))
			run_seq();
	}
	(void)refill();			/* a voice the task just started */
	s_in_vbl = 0;
}

/* From every engine function (boot.c's PROBE): a poll once a tick, so a
 * long stretch of engine work still feeds the channel. By the clock, not
 * by a count of calls: a title picture is drawn by few, long calls, and
 * every 256th call left the VM's sound unfed for most of a second there
 * (platform/vm/sound_vm.c). Ticks is a low-memory word, so the test costs
 * no trap. */
void plat_probe_poll(const char *name)
{
	static unsigned long last;
	unsigned long now = LMGetTicks();

	(void)name;
	if (now != last) {
		last = now;
		mac_vbl_poll();
	}
}

int plat_sound_init(void)
{
	s_vbl_tick = s_seq_tick = ticks_now();
	s_chan = NULL;
	if (SndNewChannel(&s_chan, sampledSynth, MAC_INITMONO,
			  NewSndCallbackUPP(snd_done)) != noErr) {
		s_chan = NULL;
		dbg_log("snd: no Sound Manager channel, silent");
		return 1;			/* no sound: the shim continues silent */
	}
	dbg_log("snd: Sound Manager channel, 22254 Hz mono");
	mix_hz = MAC_HZ;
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
	if (s_chan != NULL) {
		(void)SndDisposeChannel(s_chan, true);
		s_chan = NULL;
	}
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

/* The engine waits for an effect by spinning on this (l7ee0, as the Mac
 * spins on the Sound Driver's busy word), and here the mixer moves only
 * when something polls: so the wait polls, or it never ends. */
int plat_sound_playing(void)
{
	if (!s_open)
		return 0;
	mac_vbl_poll();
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
	mac_vbl_poll();
}

void plat_sound_set_vbl_hook(void (*fn)(void))
{
	s_vbl_hook = fn;
}

/* No MIDI port. */
int  plat_midi_init(void) { return 0; }
int  plat_midi_enabled(void) { return 0; }
int  plat_midi_adlib(void) { return 0; }
int  plat_midi_song(const unsigned char *xmi, long len) { (void)xmi; (void)len; return 0; }
void plat_midi_stop(void) { }
void plat_midi_mute(int muted) { (void)muted; }
int  plat_midi_playing(void) { return 0; }
void plat_midi_vbl(unsigned long hz200) { (void)hz200; }
void plat_midi_poll(void) { }
void plat_midi_shutdown(void) { }

#endif /* FRUA_MAC */
