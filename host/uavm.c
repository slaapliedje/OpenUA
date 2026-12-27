/*
 * uavm — runs OpenUA's 68k engine on a modern machine (ADR-0027).
 *
 *   uavm [-C game_folder] [-m megabytes] openua.vm
 *
 * The guest is a GEMDOS program (MACHINE=vm). It is loaded and relocated
 * as TOS would, given a basepage and the whole of memory as its TPA, and
 * started in user mode. There is no ROM: every trap it makes is caught
 * before the CPU takes it (Musashi's trap callback) and done here.
 *
 * Low memory:
 *   0x000..0x3ff  vectors: every exception points at a stub that reports it
 *   0x4ba         _hz_200, served from the host clock on every read
 *   0x4f2         _sysbase -> a small OS header (TOS 4.04)
 *   0x5a0         _p_cookies -> a jar at 0x600 with _CPU (68030) and _FPU (none)
 *   0x800..       the exception stubs (trap #11), the Supexec return (trap #10)
 *   ..0x8000      the supervisor stack
 *   0x10000       the program's basepage, then its text, data and bss
 */
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <signal.h>
#include <unistd.h>
#ifndef __DOS__
#include <sys/time.h>

#include <SDL.h>
#endif

#include "m68k.h"
#include "uavm.h"

uint8_t  *g_ram;
uint32_t  g_ram_size = 64u << 20;
int       g_quit;
static int s_exit_code;

#define HZ200_ADDR   0x4baU
#define SYSBASE_ADDR 0x4f2U
#define COOKIE_ADDR  0x5a0U
#define OSHDR_ADDR   0x700U
#define JAR_ADDR     0x600U
#define STUB_BASE    0x800U		/* 4 bytes a vector: trap #11, nop */
#define SUPRET_ADDR  0xb00U		/* trap #10 */
#define TERM_ADDR    0xb04U		/* a program that returns: Pterm0 */
#define SSP_TOP      0x8000U
#define ENV_ADDR     0x8000U
#define BP_ADDR      0x10000U

/* --- the clock ------------------------------------------------------------- */

#ifndef __DOS__			/* DOS: the PIT, in video_dos.c */
static struct timeval s_t0;

uint32_t host_ms(void)
{
	struct timeval t;

	gettimeofday(&t, NULL);
	return (uint32_t)((t.tv_sec - s_t0.tv_sec) * 1000 + (t.tv_usec - s_t0.tv_usec) / 1000);
}
#endif

/* --- logging ----------------------------------------------------------------- */

static FILE *s_log;
static int   s_log_stderr;

void uavm_log(const char *s)
{
	if (s_log == NULL) {
		char p[4096];
		path_join(p, sizeof p, gemdos_root(), "DBG.LOG");
		s_log = fopen(p, "w");
	}
	if (s_log != NULL) {
		fputs(s, s_log);
		fputc('\n', s_log);
		fflush(s_log);
	}
	if (s_log_stderr)
		fprintf(stderr, "%s\n", s);
}

void guest_str(uint32_t a, char *out, size_t n)
{
	size_t i;

	for (i = 0; i + 1 < n; i++) {
		uint32_t c = rd8(a + (uint32_t)i);
		if (c == 0)
			break;
		out[i] = (char)c;
	}
	out[i] = '\0';
}

/* --- memory for the core --------------------------------------------------- */

static int s_badref;

static void bad(uint32_t a, const char *what)
{
	if (s_badref++ < 16)
		fprintf(stderr, "uavm: %s outside memory at %08x (pc %08x)\n", what, a,
		        m68k_get_reg(NULL, M68K_REG_PPC));
}

unsigned int m68k_read_memory_8(unsigned int a)
{
	if (a < g_ram_size) return g_ram[a];
	bad(a, "read"); return 0;
}

unsigned int m68k_read_memory_16(unsigned int a)
{
	if (a < g_ram_size - 1) return (unsigned)g_ram[a] << 8 | g_ram[a + 1];
	bad(a, "read"); return 0;
}

unsigned int m68k_read_memory_32(unsigned int a)
{
	if (a == HZ200_ADDR)
		return host_ms() / 5;
	if (a < g_ram_size - 3)
		return (unsigned)g_ram[a] << 24 | (unsigned)g_ram[a + 1] << 16
		     | (unsigned)g_ram[a + 2] << 8 | g_ram[a + 3];
	bad(a, "read"); return 0;
}

unsigned int m68k_read_disassembler_8(unsigned int a)  { return rd8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return rd16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return rd32(a); }

void m68k_write_memory_8(unsigned int a, unsigned int v)
{
	if (a < g_ram_size) g_ram[a] = (uint8_t)v; else bad(a, "write");
}

void m68k_write_memory_16(unsigned int a, unsigned int v)
{
	if (a < g_ram_size - 1) { g_ram[a] = (uint8_t)(v >> 8); g_ram[a + 1] = (uint8_t)v; }
	else bad(a, "write");
}

void m68k_write_memory_32(unsigned int a, unsigned int v)
{
	if (a < g_ram_size - 3) {
		g_ram[a] = (uint8_t)(v >> 24); g_ram[a + 1] = (uint8_t)(v >> 16);
		g_ram[a + 2] = (uint8_t)(v >> 8); g_ram[a + 3] = (uint8_t)v;
	} else bad(a, "write");
}

/* --- registers ------------------------------------------------------------- */

static uint32_t reg(m68k_register_t r)       { return m68k_get_reg(NULL, r); }
static void     setreg(m68k_register_t r, uint32_t v) { m68k_set_reg(r, v); }

/* Musashi's SR write leaves A7 alone ("nosp"): moving between user and
 * supervisor mode, swap the stack pointers here as the CPU would. */
static void set_sr(uint32_t sr)
{
	uint32_t old = reg(M68K_REG_SR);

	if ((old & 0x2000) && !(sr & 0x2000)) {
		uint32_t isp = reg(M68K_REG_A7), usp = reg(M68K_REG_USP);
		setreg(M68K_REG_SR, sr);
		setreg(M68K_REG_A7, usp);
		setreg(M68K_REG_ISP, isp);
	} else if (!(old & 0x2000) && (sr & 0x2000)) {
		uint32_t usp = reg(M68K_REG_A7), isp = reg(M68K_REG_ISP);
		setreg(M68K_REG_SR, sr);
		setreg(M68K_REG_A7, isp);
		setreg(M68K_REG_USP, usp);
	} else {
		setreg(M68K_REG_SR, sr);
	}
}

static void dump_regs(void)
{
	int i;
	char buf[128];

	for (i = 0; i < 8; i++)
		fprintf(stderr, "  d%d %08x   a%d %08x\n", i, reg(M68K_REG_D0 + i),
		        i, reg(M68K_REG_A0 + i));
	fprintf(stderr, "  pc %08x  sr %04x  usp %08x  isp %08x\n", reg(M68K_REG_PC),
	        reg(M68K_REG_SR), reg(M68K_REG_USP), reg(M68K_REG_ISP));
	m68k_disassemble(buf, reg(M68K_REG_PPC), M68K_CPU_TYPE_68020);
	fprintf(stderr, "  at %08x: %s\n", reg(M68K_REG_PPC), buf);
}

static void stop(int code)
{
	s_exit_code = code;
	g_quit = 1;
	m68k_end_timeslice();
}

/* --- Supexec: run a guest function in supervisor mode ------------------------ */

#define SUPEXEC_DEPTH 8
static struct { uint32_t pc, sr; } s_supexec[SUPEXEC_DEPTH];
static int s_supexec_n;

static void supexec(uint32_t fn)
{
	uint32_t ssp;

	if (s_supexec_n >= SUPEXEC_DEPTH) {
		setreg(M68K_REG_D0, 0);
		return;
	}
	s_supexec[s_supexec_n].pc = reg(M68K_REG_PC);
	s_supexec[s_supexec_n].sr = reg(M68K_REG_SR);
	s_supexec_n++;
	set_sr(reg(M68K_REG_SR) | 0x2000);
	ssp = reg(M68K_REG_A7) - 4;
	wr32(ssp, SUPRET_ADDR);
	setreg(M68K_REG_A7, ssp);
	setreg(M68K_REG_PC, fn);
}

static void supexec_return(void)
{
	if (s_supexec_n == 0)
		return;
	s_supexec_n--;
	set_sr(s_supexec[s_supexec_n].sr);
	setreg(M68K_REG_PC, s_supexec[s_supexec_n].pc);
}

/* GEMDOS Super(): TOS's rules for the two stacks. */
static int32_t super(uint32_t arg)
{
	uint32_t sr = reg(M68K_REG_SR), cur = reg(M68K_REG_A7);

	if (arg == 1)
		return (sr & 0x2000) ? -1 : 0;
	if (!(sr & 0x2000)) {
		uint32_t old_ssp = reg(M68K_REG_ISP);
		set_sr(sr | 0x2000);
		setreg(M68K_REG_A7, arg == 0 ? cur : arg);
		return (int32_t)old_ssp;
	}
	set_sr(sr & ~0x2000u);
	setreg(M68K_REG_A7, cur);
	setreg(M68K_REG_ISP, arg);
	return 0;
}

/* --- BIOS and XBIOS ---------------------------------------------------------- */

static void once(const char *what, int fn)
{
	static unsigned char seen[3][256];
	int k = what[0] == 'G' ? 0 : what[0] == 'B' ? 1 : 2;

	if (fn >= 0 && fn < 256 && !seen[k][fn]) {
		seen[k][fn] = 1;
		fprintf(stderr, "uavm: %s %d not carried out (returned 0)\n", what, fn);
	}
}

static uint32_t dos_datetime(void)
{
	time_t t = time(NULL);
	struct tm *tm = localtime(&t);

	return (uint32_t)((tm->tm_year - 80) << 25 | (tm->tm_mon + 1) << 21 | tm->tm_mday << 16
	                  | tm->tm_hour << 11 | tm->tm_min << 5 | tm->tm_sec / 2);
}

static int32_t bios_call(uint32_t sp)
{
	int fn = (int)rd16(sp);

	switch (fn) {
	case 1:  return 0;				/* Bconstat */
	case 2:  return 0;				/* Bconin */
	case 3:  fputc((int)rd16(sp + 4), stderr); return 0;	/* Bconout */
	case 5: {					/* Setexc */
		uint32_t v = rd16(sp + 2) & 0xff, a = rd32(sp + 4), old = rd32(v * 4);
		if (a != 0xffffffffu)
			wr32(v * 4, a);
		return (int32_t)old;
	}
	case 6:  return 5;				/* Tickcal */
	case 10: return 1 << 2;				/* Drvmap: C: */
	case 11: return input_kb_shift();		/* Kbshift */
	default: once("BIOS", fn); return 0;
	}
}

static int32_t xbios_call(uint32_t sp)
{
	int fn = (int)rd16(sp);

	switch (fn) {
	case 17: return rand() & 0xffffff;		/* Random */
	case 23: return (int32_t)dos_datetime();	/* Gettime */
	case 38: supexec(rd32(sp + 2)); return (int32_t)reg(M68K_REG_D0);
	default: once("XBIOS", fn); return 0;
	}
}

/* --- trap #15: the VM's own calls ------------------------------------------- */

static uint32_t s_spin_tick, s_spin_n;

static unsigned long s_vmcount[32];
static uint64_t s_cycles;		/* 68k cycles run, for UAVM_STATS */
static int s_in_slice;			/* inside m68k_execute */

/* 68k cycles run so far, the current slice included: the DOS clock
 * reads the timer chip again only once the guest has run a while. */
uint64_t vm_cycle_count(void)
{
	return s_cycles + (s_in_slice ? (uint64_t)m68k_cycles_run() : 0u);
}
static uint32_t s_idle_ms;		/* of which waiting for the next tick */
static uint64_t s_busy_cycles;		/* in slices that never waited ... */
static uint32_t s_busy_ms;		/* ... and the time they took */

#if defined(SIGUSR1) || defined(__DOS__)
#ifdef __DOS__
void vm_stats(void)		/* video_dos.c calls it with each UAVM_SHOTS shot */
#else
static void vm_stats(void)
#endif
{
	FILE *f = stderr;
	int i;

	if (getenv("UAVM_STATS") == NULL)
		return;
#ifdef __DOS__
	/* DOS's shell cannot redirect stderr */
	if ((f = fopen("UAVMSTAT.TXT", "a")) == NULL)
		return;
	fprintf(f, "at %u ms, pc %08x\n", (unsigned)host_ms(), (unsigned)reg(M68K_REG_PC));
	audio_stats(f);
#endif
	midi_stats(f);
	opl_stats(f);
	fprintf(f, "uavm: %lu million 68k cycles in %u ms, %u ms of it idle\n",
	        (unsigned long)(s_cycles / 1000000u), (unsigned)host_ms(), (unsigned)s_idle_ms);
	if (s_busy_ms > 0)
		fprintf(f, "uavm: busy, %lu thousand 68k cycles a second (%lu million in %u ms)\n",
		        (unsigned long)(s_busy_cycles / s_busy_ms),
		        (unsigned long)(s_busy_cycles / 1000000u), (unsigned)s_busy_ms);
	for (i = 0; i < 32; i++)
		if (s_vmcount[i])
			fprintf(f, "uavm: vm call %2d x %lu\n", i, s_vmcount[i]);
#ifdef __DOS__
	fclose(f);
#endif
}
#endif

static int32_t vm_call(void)
{
	uint32_t fn = reg(M68K_REG_D0), a = reg(M68K_REG_D1), b = reg(M68K_REG_D2),
	         c = reg(M68K_REG_D3), d = reg(M68K_REG_D4);
	char s[1024];

	s_vmcount[fn & 31]++;

	switch (fn) {
	case VM_LOG:
		guest_str(a, s, sizeof s);
		uavm_log(s);
		return 0;
	case VM_PUTS:
		guest_str(a, s, sizeof s);
		fputs(s, stderr);
		return 0;
	case VM_ALERT:
		guest_str(a, s, sizeof s);
		fprintf(stderr, "OpenUA: %s\n", s);
		return 0;
	case VM_DISPLAY_INIT:
		return video_init();
	case VM_DISPLAY_SHUTDOWN:
		return 0;
	case VM_PRESENT:
		video_present(a, b, (int)c, (int)d);
		return 0;
	case VM_PALETTE:
		video_palette(a, (int)b, (int)c, (int)d);
		return 0;
	case VM_TICKS: {
		/* The engine waits by polling the clock and its input. When it
		 * asks within one tick and nothing has come in, it is waiting:
		 * sleep until the next tick or an event, as the X11 port does. */
		uint32_t ms = host_ms(), tick = ms * 60 / 1000;

		video_flush(0);
		input_pump();
		if (tick != s_spin_tick) {
			s_spin_tick = tick;
			s_spin_n = 0;
		} else if (++s_spin_n >= 3) {
			s_spin_n = 0;
			host_idle_until((tick + 1) * 1000 / 60 + 1);
			s_idle_ms += host_ms() - ms;
			ms = host_ms();
			tick = ms * 60 / 1000;
		}
		return (int32_t)tick;
	}
	case VM_MS:
		return (int32_t)host_ms();
	case VM_KB_POLL: {
		long k;

		input_pump();
		s_spin_n = 0;
		k = input_kb_poll();
		if (k >= 0 && s_log_stderr)
			fprintf(stderr, "uavm: key %02lx at %u ms\n", k & 0xff, (unsigned)host_ms());
		return k;
	}
	case VM_KB_AVAIL:
		input_pump();
		return input_kb_avail();
	case VM_KB_SHIFT:
		input_pump();
		return input_kb_shift();
	case VM_MOUSE_POS:
		input_pump();
		return input_mouse_pos();
	case VM_MOUSE_BTN:
		input_pump();
		return input_mouse_btn();
	case VM_MOUSE_TAKE:
		input_pump();
		return input_mouse_take();
	case VM_INPUT_INIT:
		input_init((int)a, (int)b);
		return 0;
	case VM_DATETIME: {
		time_t t = time(NULL);
		struct tm *tm = localtime(&t);
		wr32(a, (uint32_t)tm->tm_year + 1900); wr32(a + 4, (uint32_t)tm->tm_mon + 1);
		wr32(a + 8, (uint32_t)tm->tm_mday);    wr32(a + 12, (uint32_t)tm->tm_hour);
		wr32(a + 16, (uint32_t)tm->tm_min);    wr32(a + 20, (uint32_t)tm->tm_sec);
		return 0;
	}
	case VM_MEM_FREE:
		return (int32_t)mem_largest_free();
	case VM_AUDIO_OPEN:
		return audio_open((int)a, (int)b);
	case VM_AUDIO_WRITE:
		audio_write(a, b);
		return 0;
	case VM_AUDIO_QUEUED:
		return audio_queued();
	case VM_MIDI_OPEN:
		return midi_open();
	case VM_MIDI_WRITE:
		return midi_write(a, b);
	case VM_MIDI_DISCARD:
		midi_discard();
		return 0;
	case VM_OPL_OPEN:
		return opl_open(a, b);
	case VM_OPL_SONG:
		return opl_song(a, b);
	case VM_OPL_STOP:
		opl_stop();
		return 0;
	case VM_OPL_MUTE:
		opl_mute((int)a);
		return 0;
	default:
		fprintf(stderr, "uavm: unknown VM call %u\n", fn);
		return -1;
	}
}

/* --- the trap callback ------------------------------------------------------- */

int uavm_trap(int t)
{
	uint32_t sp = reg(M68K_REG_A7);
	int32_t r;

	midi_pump();

	switch (t) {
	case 1:
		if (rd16(sp) == 0x20) {			/* Super */
			r = super(rd32(sp + 2));
		} else if (rd16(sp) == 0x00 || rd16(sp) == 0x4c || rd16(sp) == 0x31) {
			stop(rd16(sp) == 0x00 ? 0 : (int16_t)rd16(sp + 2));	/* Pterm */
			return 1;
		} else {
#ifdef __DOS__
			audio_poll();		/* a load is mostly GEMDOS calls */
#endif
			r = gemdos_call(sp);
		}
		break;
	case 13:
		r = bios_call(sp);
		break;
	case 14:
		if (rd16(sp) == 38) {			/* Supexec leaves d0 to the function */
			supexec(rd32(sp + 2));
			return 1;
		}
		r = xbios_call(sp);
		break;
	case 15:
		r = vm_call();
		break;
	case 10:					/* the end of a Supexec */
		supexec_return();
		return 1;
	case 11: {					/* an exception the guest took */
		uint32_t v = (reg(M68K_REG_PC) - 2 - STUB_BASE) / 4;
		fprintf(stderr, "uavm: guest exception %u at pc %08x (sr %04x)\n", v,
		        rd32(sp + 2), rd16(sp));
		dump_regs();
		stop(128 + (int)v);
		return 1;
	}
	default:
		return 0;				/* taken: lands on a stub */
	}
	setreg(M68K_REG_D0, (uint32_t)r);
	return 1;
}

/* --- loading the program ------------------------------------------------------ */

static uint32_t load_prg(const char *path, const char *cmdline)
{
	FILE *f = fopen(path, "rb");
	uint8_t h[28];
	uint32_t tlen, dlen, blen, slen, tbase, p, fix, end;
	long size;
	uint8_t *buf;
	int c;

	if (f == NULL) {
		perror(path);
		exit(1);
	}
	if (fread(h, 1, 28, f) != 28 || h[0] != 0x60 || h[1] != 0x1a) {
		fprintf(stderr, "uavm: %s is not a GEMDOS program\n", path);
		exit(1);
	}
	tlen = (uint32_t)h[2] << 24 | h[3] << 16 | h[4] << 8 | h[5];
	dlen = (uint32_t)h[6] << 24 | h[7] << 16 | h[8] << 8 | h[9];
	blen = (uint32_t)h[10] << 24 | h[11] << 16 | h[12] << 8 | h[13];
	slen = (uint32_t)h[14] << 24 | h[15] << 16 | h[16] << 8 | h[17];
	tbase = BP_ADDR + 0x100;
	if (!in_ram(tbase, tlen + dlen + blen)) {
		fprintf(stderr, "uavm: %s does not fit in memory\n", path);
		exit(1);
	}
	if (fread(g_ram + tbase, 1, tlen + dlen, f) != tlen + dlen) {
		fprintf(stderr, "uavm: %s is cut short\n", path);
		exit(1);
	}
	memset(g_ram + tbase + tlen + dlen, 0, blen);
	/* the relocations: a first offset, then bytes (1 = 254 on, 0 = end) */
	fseek(f, 28 + (long)tlen + dlen + slen, SEEK_SET);
	if (h[26] == 0 && h[27] == 0) {			/* absflag clear */
		uint8_t b4[4];
		if (fread(b4, 1, 4, f) == 4) {
			fix = (uint32_t)b4[0] << 24 | b4[1] << 16 | b4[2] << 8 | b4[3];
			if (fix != 0) {
				p = tbase + fix;
				wr32(p, rd32(p) + tbase);
				while ((c = fgetc(f)) != EOF && c != 0) {
					if (c == 1) { p += 254; continue; }
					p += (uint32_t)c;
					wr32(p, rd32(p) + tbase);
				}
			}
		}
	}
	(void)size; (void)buf;
	fclose(f);

	/* the basepage */
	memset(g_ram + BP_ADDR, 0, 0x100);
	wr32(BP_ADDR + 0x00, BP_ADDR);			/* p_lowtpa */
	wr32(BP_ADDR + 0x04, g_ram_size);		/* p_hitpa */
	wr32(BP_ADDR + 0x08, tbase);
	wr32(BP_ADDR + 0x0c, tlen);
	wr32(BP_ADDR + 0x10, tbase + tlen);
	wr32(BP_ADDR + 0x14, dlen);
	wr32(BP_ADDR + 0x18, tbase + tlen + dlen);
	wr32(BP_ADDR + 0x1c, blen);
	wr32(BP_ADDR + 0x20, BP_ADDR + 0x80);		/* p_dta */
	wr32(BP_ADDR + 0x2c, ENV_ADDR);			/* p_env */
	{
		size_t n = strlen(cmdline);
		if (n > 124) n = 124;
		wr8(BP_ADDR + 0x80, (uint32_t)n);
		memcpy(g_ram + BP_ADDR + 0x81, cmdline, n);
		wr8(BP_ADDR + 0x81 + (uint32_t)n, 0);
	}
	end = tbase + tlen + dlen + blen;
	mem_init(end, g_ram_size);
	return tbase;
}

static void low_memory(void)
{
	uint32_t v;
	static const char env[] = "PATH=C:\\\0\0";

	for (v = 0; v < 256; v++) {
		wr32(v * 4, STUB_BASE + v * 4);
		wr16(STUB_BASE + v * 4, 0x4e4b);		/* trap #11 */
		wr16(STUB_BASE + v * 4 + 2, 0x4e71);	/* nop */
	}
	wr16(SUPRET_ADDR, 0x4e4a);			/* trap #10 */
	wr16(TERM_ADDR, 0x4267);			/* clr.w -(sp) */
	wr16(TERM_ADDR + 2, 0x4e41);			/* trap #1: Pterm0 */
	/* a TOS 4.04 header, for anything that asks _sysbase */
	wr32(SYSBASE_ADDR, OSHDR_ADDR);
	wr16(OSHDR_ADDR + 0, 0x602e);
	wr16(OSHDR_ADDR + 2, 0x0404);
	wr32(OSHDR_ADDR + 4, OSHDR_ADDR);
	wr32(OSHDR_ADDR + 8, OSHDR_ADDR);
	wr32(OSHDR_ADDR + 0x14, 0x12241992);
	/* a cookie jar: the C runtime refuses to start without _CPU >= 20 */
	wr32(COOKIE_ADDR, JAR_ADDR);
	wr32(JAR_ADDR + 0, 0x5f435055); wr32(JAR_ADDR + 4, 30);	/* _CPU: 68030 */
	wr32(JAR_ADDR + 8, 0x5f465055); wr32(JAR_ADDR + 12, 0);	/* _FPU: none */
	wr32(JAR_ADDR + 16, 0);         wr32(JAR_ADDR + 20, 16);	/* end, 16 slots */
	memcpy(g_ram + ENV_ADDR, env, sizeof env);
}

#ifdef SIGUSR1
static void on_usr1(int sig)
{
	(void)sig;
	vm_stats();
	video_shot(getenv("UAVM_SHOT") != NULL ? getenv("UAVM_SHOT") : "uavm-shot.ppm");
	signal(SIGUSR1, on_usr1);
}
#endif

static void usage(void)
{
	fprintf(stderr, "usage: uavm [-C game_folder] [-m megabytes] [openua.vm]\n"
	                "  (with neither, the folder uavm is in, and the openua.vm in it)\n");
	exit(2);
}

#ifdef _WIN32
#include <windows.h>
/* A GUI program (no console window of its own when double-clicked), but
 * started from a console it writes its messages there. */
static void win_console(void)
{
	HANDLE h = GetStdHandle(STD_ERROR_HANDLE);

	if ((h == NULL || h == INVALID_HANDLE_VALUE)	/* not redirected */
	    && AttachConsole(ATTACH_PARENT_PROCESS)) {
		(void)freopen("CONOUT$", "w", stderr);
		(void)freopen("CONOUT$", "w", stdout);
	}
}
#endif

int main(int argc, char **argv)
{
	const char *root = NULL, *prg = NULL;
	uint32_t entry, usp;
	int i;

#ifdef _WIN32
	win_console();
#endif
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-C") && i + 1 < argc)
			root = argv[++i];
		else if (!strcmp(argv[i], "-m") && i + 1 < argc)
			g_ram_size = (uint32_t)atoi(argv[++i]) << 20;
		else if (argv[i][0] == '-')
			usage();
		else
			prg = argv[i];
	}
	if (prg == NULL || root == NULL) {
		/* started with nothing (a double-click): the folder uavm is in is
		 * the game folder, and openua.vm is beside it, as frua.prg is in
		 * the game folder on the Atari */
		static char vm[4096];
#ifdef __DOS__
		/* the folder of the program's own path */
		static char dir[4096];
		char *base = dir, *cut;

		snprintf(dir, sizeof dir, "%s", argv[0]);
		cut = strrchr(dir, '\\');
		if (cut == NULL || strrchr(dir, '/') > cut)
			cut = strrchr(dir, '/');
		if (cut == NULL)
			cut = strrchr(dir, ':');
		if (cut != NULL)
			cut[1] = 0;
		else
			strcpy(dir, ".\\");
#else
		char *base = SDL_GetBasePath();
#endif

		if (base == NULL)
			usage();
		if (prg == NULL) {
			snprintf(vm, sizeof vm, "%sopenua.vm", base);
			prg = vm;
		}
		if (root == NULL)
			root = base;
	}
	if (g_ram_size < (4u << 20) || g_ram_size > (512u << 20))
		usage();
	s_log_stderr = getenv("UAVM_LOG") != NULL;
#ifdef __DOS__
	/* the DOS shell cannot redirect stderr, and mode 13h hides it */
	if (getenv("UAVM_ERRFILE") != NULL)
		(void)freopen(getenv("UAVM_ERRFILE"), "w", stderr);
#endif
#ifndef __DOS__
	gettimeofday(&s_t0, NULL);
#else
	(void)host_ms();		/* starts the clock */
#endif
	g_ram = calloc(g_ram_size, 1);
	if (g_ram == NULL) {
		fprintf(stderr, "uavm: no memory\n");
		return 1;
	}
	{
		/* the program path is the host's; a relative one stays relative
		 * to where uavm was started, before the game folder is entered */
		char *abs = realpath(prg, NULL);
		if (abs != NULL)
			prg = abs;
	}
	gemdos_init(root);
	low_memory();
	entry = load_prg(prg, "");

	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68020);
	wr32(0, SSP_TOP);
	wr32(4, entry);
	m68k_pulse_reset();
	/* restore the reset vectors' slots to stubs */
	wr32(0, STUB_BASE);
	wr32(4, STUB_BASE + 4);
	/* the program's stack: the top of its TPA, the basepage at 4(sp) */
	usp = g_ram_size - 8;
	wr32(usp + 4, BP_ADDR);
	wr32(usp, TERM_ADDR);
	set_sr(0x0000);					/* user mode */
	setreg(M68K_REG_A7, usp);
	setreg(M68K_REG_PC, entry);
#ifdef SIGUSR1
	signal(SIGUSR1, on_usr1);
#endif

	while (!g_quit) {
		uint32_t t0 = host_ms(), idle0 = s_idle_ms;
		int cyc;

		s_in_slice = 1;
		cyc = m68k_execute(200000);
		s_in_slice = 0;
		midi_pump();
#ifdef __DOS__
		audio_stall_sample(reg(M68K_REG_PC));
#endif
		s_cycles += (uint64_t)cyc;
		if (s_idle_ms == idle0) {	/* a slice that never waited */
			s_busy_cycles += (uint64_t)cyc;
			s_busy_ms += host_ms() - t0;
		}
		video_flush(0);
		input_pump();
	}
	midi_close();
	opl_close();
	video_flush(1);
	if (s_log != NULL)
		fclose(s_log);
	return s_exit_code;
}
