/*
 * The VM's half of the MIDI music player (platform/midi_seq.c): the host's
 * MIDI port (host/midi.c), reached through trap #15. On DOS that is an
 * MPU-401, on Windows winmm's MIDI mapper, elsewhere a raw MIDI device
 * named by UAVM_MIDI.
 *
 * The host keeps the time: this is a timed port, as Atari System V's
 * /dev/midit is (midi_out_unix.c). The player runs the score a second
 * ahead and puts 0xF9 n, "wait n ms", before each tick's bytes; the host
 * stamps every byte with its time and sends it then. So the notes keep
 * time however unevenly the guest runs, and a load or a long picture
 * delays only the guest's next second, not what is already queued.
 *
 * sound.cfg in the game folder opts in, as on the Atari (music=midi,
 * midi=gm|mt32; midi_cfg_apply in midi_seq.c).
 *
 * music=adlib plays the DOS release's AdLib arrangement instead: the bank
 * (INSTR.AD, beside the program) goes to the host once, and each song's
 * XMIDI whole; the host plays it through the AIL Ad Lib driver on its FM
 * chip, real on DOS, emulated elsewhere (host/opl.c).
 */
#ifdef FRUA_VM

#include <mint/osbind.h>
#include "dbglog.h"
#include "plat_midi.h"
#include "vmcall.h"

#define LEAD_US		1000000L	/* how far ahead the score runs */
#define STAGE		1024		/* bytes staged for one host call */

static int s_port;
static int s_opl;			/* 2: the host's FM chip is in the sound */
static unsigned char s_bank[16384];	/* INSTR.AD, 3982 bytes in FRUA */
static unsigned char s_stage[STAGE];
static int s_staged;

int midi_hw_ready(void)
{
	return s_staged < STAGE;
}

void midi_hw_put(unsigned char b)
{
	if (s_staged < STAGE)
		s_stage[s_staged++] = b;
}

/* the staged bytes in one call */
void midi_hw_commit(void)
{
	if (s_staged > 0 && s_port)
		(void)vmcall2(VM_MIDI_WRITE, s_stage, s_staged);
	s_staged = 0;
}

void midi_hw_discard(void)
{
	s_staged = 0;
	if (s_port)
		(void)vmcall0(VM_MIDI_DISCARD);
}

long midi_hw_lead_us(void)
{
	return s_port ? LEAD_US : 0;
}

int midi_hw_vbl_bytes(void)
{
	return STAGE;
}

void midi_hw_flush(void)
{
	while (midi_seq_pending())
		midi_seq_drain(STAGE, 1);
}

/* the sound must keep flowing while an emulated chip plays a song */
int vm_opl_feed(void)
{
	return s_opl == 2 && plat_midi_playing();
}

int midi_hw_opl_song(const unsigned char *xmi, long len)
{
	return (int)vmcall2(VM_OPL_SONG, xmi, len);
}

void midi_hw_opl_stop(void)
{
	(void)vmcall0(VM_OPL_STOP);
}

void midi_hw_opl_mute(int muted)
{
	(void)vmcall1(VM_OPL_MUTE, muted);
}

int plat_midi_init(void)
{
	char buf[160];
	long fh, n;

	fh = Fopen("sound.cfg", 0);
	if (fh < 0) {
		plat_midi_configure(0, 1);
		return -1;			/* not opted in: the normal case */
	}
	n = Fread((short)fh, (long)sizeof buf - 1, buf);
	Fclose((short)fh);
	if (midi_cfg_apply(buf, n) != 0)
		return -1;
	if (plat_midi_adlib()) {
		fh = Fopen("INSTR.AD", 0);
		n = fh < 0 ? -1 : Fread((short)fh, (long)sizeof s_bank, s_bank);
		if (fh >= 0)
			Fclose((short)fh);
		if (n <= 0 || (s_opl = (int)vmcall2(VM_OPL_OPEN, s_bank, n)) <= 0) {
			dbg_file_str("midi: adlib: ", n <= 0 ? "no INSTR.AD" : "no FM chip");
			plat_midi_configure(0, 1);
			return -1;
		}
		return 0;
	}
	s_port = vmcall0(VM_MIDI_OPEN) > 0;
	if (!s_port) {
		plat_midi_configure(0, 1);	/* no port: the synth plays */
		return -1;
	}
	return 0;
}

#endif /* FRUA_VM */
