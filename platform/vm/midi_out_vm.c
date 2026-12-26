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
 */
#ifdef FRUA_VM

#include <mint/osbind.h>
#include "plat_midi.h"
#include "vmcall.h"

#define LEAD_US		1000000L	/* how far ahead the score runs */
#define STAGE		1024		/* bytes staged for one host call */

static int s_port;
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
	s_port = vmcall0(VM_MIDI_OPEN) > 0;
	if (!s_port) {
		plat_midi_configure(0, 1);	/* no port: the synth plays */
		return -1;
	}
	return 0;
}

#endif /* FRUA_VM */
