/*
 * uavm — the modern-host runner for OpenUA (ADR-0027).
 *
 * It runs the engine's 68k build (MACHINE=vm, an ordinary Atari program)
 * in the Musashi 68k core, with no TOS ROM and no emulated hardware: the
 * program's GEMDOS, BIOS and XBIOS traps are carried out here on the
 * host's own files (as Hatari's GEMDOS drive does), and its screen,
 * input and clock come through trap #15 (platform/vm/vmcall.h).
 */
#ifndef UAVM_H
#define UAVM_H

#include <stdint.h>
#include <stdio.h>

/* Windows (MinGW-w64): what POSIX spells otherwise */
#if defined(_WIN32) || defined(__DOS__)
#include <stdlib.h>
#include <direct.h>
#define realpath(p, r)	_fullpath((r), (p), 0)
#define mkdir(p, m)	_mkdir(p)
#endif

/* trap #15 calls: the same list as platform/vm/vmcall.h */
enum {
	VM_LOG = 1, VM_PUTS, VM_DISPLAY_INIT, VM_PRESENT, VM_PALETTE,
	VM_TICKS, VM_KB_POLL, VM_KB_AVAIL, VM_KB_SHIFT, VM_MOUSE_POS,
	VM_MOUSE_BTN, VM_MOUSE_TAKE, VM_DATETIME, VM_ALERT, VM_MS,
	VM_INPUT_INIT, VM_DISPLAY_SHUTDOWN, VM_MEM_FREE,
	VM_AUDIO_OPEN, VM_AUDIO_WRITE, VM_AUDIO_QUEUED,
	VM_MIDI_OPEN, VM_MIDI_WRITE, VM_MIDI_DISCARD,
	VM_OPL_OPEN, VM_OPL_SONG, VM_OPL_STOP, VM_OPL_MUTE
};

/* audio.c */
long audio_open(int rate, int channels);
void audio_write(uint32_t guest, uint32_t bytes);
long audio_queued(void);
void audio_close(void);
void audio_poll(void);		/* DOS: keeps the card's loop in step */
void audio_stats(FILE *f);	/* DOS: UAVM_STATS */
void audio_stall_sample(uint32_t pc);	/* DOS: UAVM_STALLPC */

/* the MIDI port (midi.c) */
long midi_open(void);
long midi_write(uint32_t guest, uint32_t n);
void midi_discard(void);
void midi_pump(void);		/* send what is due: call often */
int  midi_busy(void);		/* something waits to be sent */
void midi_close(void);
void midi_stats(FILE *f);
/* AdLib music (opl.c): the song played through the AIL Ad Lib driver */
long opl_open(uint32_t bank, uint32_t len);	/* INSTR.AD; 1 a chip, 2 emulated in the sound */
long opl_song(uint32_t xmi, uint32_t len);	/* 0 = playing */
void opl_stop(void);
void opl_mute(int muted);
void opl_pump(void);		/* DOS: the writes that are due */
int  opl_busy(void);
void opl_mix(int8_t *s, uint32_t frames, int channels, int rate);	/* not DOS */
void opl_close(void);
void opl_stats(FILE *f);

/* guest memory */
extern uint8_t  *g_ram;
extern uint32_t  g_ram_size;

static inline int in_ram(uint32_t a, uint32_t n)
{
	return a < g_ram_size && n <= g_ram_size - a;
}
static inline uint32_t rd8(uint32_t a)  { return in_ram(a, 1) ? g_ram[a] : 0; }
static inline uint32_t rd16(uint32_t a)
{
	return in_ram(a, 2) ? (uint32_t)g_ram[a] << 8 | g_ram[a + 1] : 0;
}
static inline uint32_t rd32(uint32_t a)
{
	return in_ram(a, 4) ? (uint32_t)g_ram[a] << 24 | (uint32_t)g_ram[a + 1] << 16
	                    | (uint32_t)g_ram[a + 2] << 8 | g_ram[a + 3] : 0;
}
static inline void wr8(uint32_t a, uint32_t v)  { if (in_ram(a, 1)) g_ram[a] = (uint8_t)v; }
static inline void wr16(uint32_t a, uint32_t v)
{
	if (in_ram(a, 2)) { g_ram[a] = (uint8_t)(v >> 8); g_ram[a + 1] = (uint8_t)v; }
}
static inline void wr32(uint32_t a, uint32_t v)
{
	if (in_ram(a, 4)) {
		g_ram[a] = (uint8_t)(v >> 24); g_ram[a + 1] = (uint8_t)(v >> 16);
		g_ram[a + 2] = (uint8_t)(v >> 8); g_ram[a + 3] = (uint8_t)v;
	}
}

/* a NUL-terminated guest string, copied out (at most n-1 bytes) */
void guest_str(uint32_t a, char *out, size_t n);

/* the clock */
uint32_t host_ms(void);
#ifdef __DOS__
uint32_t host_ms_fresh(void);	/* the chip read again, not the cached time */
#endif
uint64_t vm_cycle_count(void);	/* 68k cycles so far (uavm.c) */

/* gemdos.c */
void     gemdos_init(const char *root);
int32_t  gemdos_call(uint32_t sp);	/* trap #1, args at sp */
uint32_t mem_largest_free(void);
void     mem_init(uint32_t lo, uint32_t hi);
void     mem_shrink_tpa(uint32_t bp, uint32_t newsize);
const char *gemdos_root(void);
void     path_join(char *out, size_t n, const char *dir, const char *name);

/* video.c */
int      video_init(void);
void     video_present(uint32_t pixels, uint32_t pitch, int y0, int y1);
void     video_palette(uint32_t entries, int first, int count, int stride);
void     video_flush(int force);
void     video_shot(const char *path);
void     input_pump(void);
int32_t  input_kb_poll(void);
int      input_kb_avail(void);
int      input_kb_shift(void);
int32_t  input_mouse_pos(void);
int      input_mouse_btn(void);
int      input_mouse_take(void);
void     input_init(int w, int h);
void     host_idle_until(uint32_t ms);
extern int g_quit;

void     uavm_log(const char *s);

#endif /* UAVM_H */
