/*
 * The VM guest's one door to its host (ADR-0027).
 *
 * The engine runs as an ordinary Atari program inside a 68k CPU core on a
 * modern machine (host/uavm). Its files go through GEMDOS (trap #1), which
 * the host carries out on the host's own files, as Hatari's GEMDOS drive
 * does. Everything a TOS machine would do with its hardware (the screen,
 * the keyboard and mouse, the clock, sound) is one trap #15 here: d0 the
 * call, d1..d4 its arguments, the result in d0. The host reads and writes
 * guest memory directly, so a pointer argument is just an address.
 *
 * The numbers are the contract between guest and host: append, never
 * renumber (host/uavm.h has the same list).
 */
#ifndef PLATFORM_VM_VMCALL_H
#define PLATFORM_VM_VMCALL_H

enum {
	VM_LOG = 1,		/* (const char *line)              debug log line   */
	VM_PUTS,		/* (const char *s)                 console text     */
	VM_DISPLAY_INIT,	/* (w, h) -> 0 ok                                   */
	VM_PRESENT,		/* (pixels, pitch, y0, y1)         rows y0..y1-1    */
	VM_PALETTE,		/* (entries, first, count, bytes per entry)          */
	VM_TICKS,		/* () -> 60 Hz ticks since start                    */
	VM_KB_POLL,		/* () -> (kbshift << 8 | scan), or -1               */
	VM_KB_AVAIL,		/* () -> keys waiting                               */
	VM_KB_SHIFT,		/* () -> kbshift bits (TOS Kbshift)                 */
	VM_MOUSE_POS,		/* () -> (x << 16) | y                              */
	VM_MOUSE_BTN,		/* () -> bit 0 held, bit 1 a click is pending       */
	VM_MOUSE_TAKE,		/* () -> 1 if a click was pending (and clears it)   */
	VM_DATETIME,		/* (long out[6]) y m d h mi s                       */
	VM_ALERT,		/* (const char *text)                               */
	VM_MS,			/* () -> milliseconds since start                   */
	VM_INPUT_INIT,		/* (w, h)                                           */
	VM_DISPLAY_SHUTDOWN,	/* ()                                               */
	VM_MEM_FREE,		/* () -> largest free block in bytes                */
	VM_AUDIO_OPEN,		/* (rate, channels) -> the rate opened, 0 no sound  */
	VM_AUDIO_WRITE,		/* (s8 frames, bytes)              queue them       */
	VM_AUDIO_QUEUED,	/* () -> bytes queued and not yet played            */
	VM_MIDI_OPEN,		/* () -> 1 a MIDI port is there (a timed stream)    */
	VM_MIDI_WRITE,		/* (bytes, n) -> bytes taken; 0xF9 n = wait n ms    */
	VM_MIDI_DISCARD,	/* ()  drop what is not yet sent                    */
	VM_OPL_OPEN,		/* (bank, n) -> 1 a chip, 2 emulated in the sound  */
	VM_OPL_SONG,		/* (xmi, n) -> 0 the host plays the song, looping   */
	VM_OPL_STOP,		/* ()                                               */
	VM_OPL_MUTE		/* (muted)                                          */
};

static inline long vmcall(long fn, long a, long b, long c, long d)
{
	register long d0 __asm__("d0") = fn;
	register long d1 __asm__("d1") = a;
	register long d2 __asm__("d2") = b;
	register long d3 __asm__("d3") = c;
	register long d4 __asm__("d4") = d;

	__asm__ __volatile__("trap #15"
	                     : "+d"(d0)
	                     : "d"(d1), "d"(d2), "d"(d3), "d"(d4)
	                     : "memory", "cc");
	return d0;
}

#define vmcall0(fn)             vmcall((fn), 0, 0, 0, 0)
#define vmcall1(fn, a)          vmcall((fn), (long)(a), 0, 0, 0)
#define vmcall2(fn, a, b)       vmcall((fn), (long)(a), (long)(b), 0, 0)
#define vmcall3(fn, a, b, c)    vmcall((fn), (long)(a), (long)(b), (long)(c), 0)
#define vmcall4(fn, a, b, c, d) vmcall((fn), (long)(a), (long)(b), (long)(c), (long)(d))

#endif /* PLATFORM_VM_VMCALL_H */
