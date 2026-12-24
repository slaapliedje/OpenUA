/*
 * VM sound (ADR-0027): not carried yet. The engine runs silent; what it
 * needs from the sound layer is the VBL task, which runs from here once
 * per 60 Hz tick that has passed (input_vm.c calls vm_vbl_poll whenever
 * the engine asks for the time or its input), as on the X11 port.
 */
#ifdef FRUA_VM

#include <stddef.h>

#include "plat_sound.h"
#include "plat_midi.h"
#include "vmcall.h"

static void (*s_vbl_hook)(void);
static unsigned long s_vbl_tick;
static volatile int s_in_vbl;

/* One VBL per tick since the last call; a long stall is not replayed in a
 * burst beyond 4. Not re-entered. */
void vm_vbl_poll(void)
{
	unsigned long now;
	int n = 0;

	if (s_in_vbl)
		return;
	s_in_vbl = 1;
	now = (unsigned long)vmcall0(VM_TICKS);
	if (s_vbl_tick + 4 < now)
		s_vbl_tick = now - 4;
	while (s_vbl_tick < now && n++ < 4) {
		s_vbl_tick++;
		if (s_vbl_hook != NULL)
			s_vbl_hook();
	}
	s_in_vbl = 0;
}

int  plat_sound_init(void) { return 0; }
void plat_sound_shutdown(void) { }
int  plat_sound_play_mono8(const signed char *samples, long count, int rate_hz)
{ (void)samples; (void)count; (void)rate_hz; return 0; }
void plat_sound_stop(void) { }
int  plat_sound_playing(void) { return 0; }
int  plat_sound_synth_start(const void *ftsoundrec) { (void)ftsoundrec; return 0; }
void plat_sound_synth_stop(void) { }
void plat_sound_tone(int count, int amp, int duration_ticks)
{ (void)count; (void)amp; (void)duration_ticks; }
void plat_sound_vbl(void) { }
void plat_sound_set_vbl_hook(void (*fn)(void)) { s_vbl_hook = fn; }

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
