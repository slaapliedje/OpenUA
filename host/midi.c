/*
 * uavm: the MIDI port for the guest's music (platform/vm/midi_out_vm.c).
 *
 * The guest's player (platform/midi_seq.c) sends a TIMED stream, as to
 * Atari System V's /dev/midit: before a tick's bytes, 0xF9 n means "wait n
 * ms". The guest runs the score a second ahead of the clock; this file
 * stamps each byte with the time it is due and sends it then, from
 * midi_pump(), which uavm calls between CPU slices, at every trap and
 * while a file loads. So the notes keep time however unevenly the guest
 * runs. A discard (stop, mute, a new song) drops what is not yet due.
 *
 * The port:
 *   DOS      an MPU-401 in UART mode: P of BLASTER, or UAVM_MPU=330.
 *   Windows  winmm's MIDI mapper (UAVM_MIDI=n picks device n).
 *   others   UAVM_MIDI=path, bytes written as they fall due: a raw MIDI
 *            device (/dev/snd/midiC1D0) or a file.
 * UAVM_MIDILOG=file writes "ms byte" per byte sent, to check the timing.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "uavm.h"

#ifdef __DOS__
#include <conio.h>
#endif
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

#define QSIZE	16384			/* power of two: bytes with their times */
#define WAITCMD	0xF9

static uint8_t  s_b[QSIZE];
static uint32_t s_due[QSIZE];
static unsigned s_head, s_tail;
static uint32_t s_cursor;		/* the time the next byte is due */
static int      s_want_wait;		/* the byte after 0xF9 is a wait */
static int      s_open;
static FILE    *s_log;
static unsigned long s_sent, s_late, s_dropped;

#ifdef __DOS__
static unsigned s_mpu;

static int mpu_wait_out(void)
{
	long i;

	for (i = 0; i < 100000L; i++)
		if (!(inp(s_mpu + 1) & 0x40))
			return 1;
	return 0;
}

static int mpu_ack(void)
{
	long i;

	for (i = 0; i < 100000L; i++)
		if (!(inp(s_mpu + 1) & 0x80) && inp(s_mpu) == 0xFE)
			return 1;
	return 0;
}

static int port_open(void)
{
	const char *e = getenv("UAVM_MPU"), *p;

	if (e != NULL)
		s_mpu = (unsigned)strtoul(e, NULL, 16);
	else if ((e = getenv("BLASTER")) != NULL && (p = strchr(e, 'P')) != NULL)
		s_mpu = (unsigned)strtoul(p + 1, NULL, 16);
	else
		s_mpu = 0x330;
	if (s_mpu == 0 || inp(s_mpu + 1) == 0xFF)	/* nothing on the bus */
		goto none;
	/* reset, then UART mode. A card in intelligent mode acks both; one
	 * already in UART mode, or a UART-only one (DOSBox's "uart"), acks
	 * neither, and that is no fault. */
	if (!mpu_wait_out())
		goto none;
	outp(s_mpu + 1, 0xFF);
	(void)mpu_ack();
	if (!mpu_wait_out())
		goto none;
	outp(s_mpu + 1, 0x3F);
	(void)mpu_ack();
	fprintf(stderr, "uavm: MIDI on the MPU-401 at %X\n", s_mpu);
	return 1;
none:
	fprintf(stderr, "uavm: no MPU-401 at %X\n", s_mpu);
	return 0;
}

static int port_ready(void)
{
	return !(inp(s_mpu + 1) & 0x40);
}

static void port_put(uint8_t b)
{
	outp(s_mpu, b);
}

static void port_close(void)
{
	if (mpu_wait_out())
		outp(s_mpu + 1, 0xFF);	/* back to intelligent mode, as found */
}

#elif defined(_WIN32)
static HMIDIOUT s_mo;
static uint8_t  s_msg[3];
static int      s_nmsg, s_need;

static int port_open(void)
{
	const char *e = getenv("UAVM_MIDI");
	UINT dev = e != NULL ? (UINT)atoi(e) : MIDI_MAPPER;

	if (midiOutOpen(&s_mo, dev, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
		return 0;
	return 1;
}

static int port_ready(void)
{
	return 1;
}

/* winmm takes whole messages: the stream holds only channel messages,
 * each with its status byte */
static void port_put(uint8_t b)
{
	if (b & 0x80) {
		s_msg[0] = b;
		s_nmsg = 1;
		s_need = (b & 0xE0) == 0xC0 ? 2 : 3;
		return;
	}
	if (s_nmsg == 0 || s_nmsg >= 3)
		return;
	s_msg[s_nmsg++] = b;
	if (s_nmsg == s_need) {
		midiOutShortMsg(s_mo, (DWORD)s_msg[0] | (DWORD)s_msg[1] << 8
				| (DWORD)(s_nmsg > 2 ? s_msg[2] : 0) << 16);
		s_nmsg = 1;		/* running status */
	}
}

static void port_close(void)
{
	midiOutReset(s_mo);
	midiOutClose(s_mo);
}

#else
static FILE *s_out;

static int port_open(void)
{
	const char *e = getenv("UAVM_MIDI");

	if (e == NULL || (s_out = fopen(e, "wb")) == NULL)
		return 0;
	setvbuf(s_out, NULL, _IONBF, 0);
	return 1;
}

static int port_ready(void)
{
	return 1;
}

static void port_put(uint8_t b)
{
	fputc(b, s_out);
}

static void port_close(void)
{
	fclose(s_out);
}
#endif

long midi_open(void)
{
	const char *lg;

	if (s_open)
		return 1;
	if (!port_open())
		return 0;
	s_open = 1;
	s_head = s_tail = 0;
	s_want_wait = 0;
	s_cursor = host_ms();
	if ((lg = getenv("UAVM_MIDILOG")) != NULL)
		s_log = fopen(lg, "w");
	return 1;
}

static int empty(void)
{
	return s_head == s_tail;
}

int midi_busy(void)
{
	return !empty() || opl_busy();
}

/* n guest bytes into the queue, each stamped with its time. Returns the
 * bytes taken (all of them unless the queue is full). */
long midi_write(uint32_t guest, uint32_t n)
{
	uint32_t i, now = host_ms();

	if (!s_open || !in_ram(guest, n))
		return 0;
	/* an idle port starts the timeline at now: the guest's lead is ahead
	 * of the clock from here */
	if (empty() && (int32_t)(s_cursor - now) < 0)
		s_cursor = now;
	for (i = 0; i < n; i++) {
		uint8_t b = g_ram[guest + i];

		if (s_want_wait) {
			s_want_wait = 0;
			s_cursor += b;
			continue;
		}
		if (b == WAITCMD) {
			s_want_wait = 1;
			continue;
		}
		if (((s_tail + 1) & (QSIZE - 1)) == s_head) {
			s_dropped += n - i;
			return (long)i;
		}
		s_b[s_tail] = b;
		s_due[s_tail] = s_cursor;
		s_tail = (s_tail + 1) & (QSIZE - 1);
	}
	return (long)n;
}

/* drop what is not sent; what comes next plays at once */
void midi_discard(void)
{
	s_head = s_tail = 0;
	s_want_wait = 0;
	s_cursor = host_ms();
}

/* send what is due */
void midi_pump(void)
{
	uint32_t now;
	int n = 0;

#ifdef __DOS__
	/* host_ms is renewed by 68k cycles run; a pump between the pieces of
	 * a file read runs none, and would see the time the read began */
	(void)host_ms_fresh();
#endif
	opl_pump();
	if (empty())
		return;
	now = host_ms();
	while (!empty() && (int32_t)(now - s_due[s_head]) >= 0) {
		if (!port_ready())
			break;
		port_put(s_b[s_head]);
		if (now - s_due[s_head] > 20)
			s_late++;
		if (s_log != NULL)
			fprintf(s_log, "%lu %02x\n", (unsigned long)now, s_b[s_head]);
		s_sent++;
		s_head = (s_head + 1) & (QSIZE - 1);
		if (++n >= 64)
			break;			/* the rest next time */
	}
}

void midi_close(void)
{
	if (!s_open)
		return;
	/* send what is queued (the notes-off), then close */
	while (!empty()) {
		uint32_t t0 = host_ms();

		s_due[s_head] = t0;
		midi_pump();
		if (host_ms() - t0 > 1000)
			break;
	}
	port_close();
	if (s_log != NULL)
		fclose(s_log);
	s_open = 0;
}

void midi_stats(FILE *f)
{
	if (s_open || s_sent)
		fprintf(f, "midi: bytes sent %lu, more than 20 ms late %lu, "
			"dropped %lu\n", s_sent, s_late, s_dropped);
}
