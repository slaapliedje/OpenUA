/* The Miles AIL 2.x Ad Lib driver's behaviour, as ADLIB.ADV shows it: written from how the
 * driver acts, register by register, so its output can be checked against recordings of the
 * real one. */
#include <math.h>
#include <string.h>

#include "ailopl.h"

enum { SLOT_FREE, SLOT_KEYON, SLOT_KEYOFF };

/* What a slot plays: the timbre's type byte for TVFX (1 an instrument, 2 an effect). */
enum { KIND_OPL2, KIND_TVFX_INSTRUMENT, KIND_TVFX_EFFECT };

/* Registers a slot still has to write, in the order they are written. */
enum {
	UPDATE_FREQ  = 0x01,
	UPDATE_FBC   = 0x08,
	UPDATE_WS    = 0x10,
	UPDATE_ADSR  = 0x20,
	UPDATE_KSLTL = 0x40,
	UPDATE_AVEKM = 0x80,
	UPDATE_ALL   = 0xf9,
};

/* The TVFX parameters, in the order a timbre lists them. Every slot keeps all eight: the
 * registers are made from their values, and a 14-byte timbre sets them once at note-on.
 *   frequency   an effect's F-number in bits 6-15
 *   levels      the operator's output level (63 - TL) in bits 10-15
 *   priority    the slot's priority before its channel's voices are counted
 *   feedback    C0h's feedback bits in bits 13-15
 *   multipliers 20h's MULT in bits 12-15
 *   wave select the carrier's E0h in the low byte, the modulator's in the high byte */
enum { TV_FREQ, TV_LEVEL0, TV_LEVEL1, TV_PRIORITY, TV_FEEDBACK, TV_MULT0, TV_MULT1, TV_WAVE };

/* Where a TVFX timbre keeps things (gtl.h). */
#define TVFX_TYPE       3
#define TVFX_DURATION   4
#define TVFX_PARAMS     6       /* eight of {start value, key-on list, key-off list} */
#define TVFX_ENVELOPES  0x36    /* present when the first key-on list does not start here */

/* Command words in a TVFX list; any other word is a ramp's length. */
#define TVFX_JUMP       0x0000
#define TVFX_SET_VALUE  0xffff
#define TVFX_SET_BITS   0xfffe
#define TVFX_MAX_COMMANDS 10    /* commands without a ramp before a list counts as ended */

enum {
	CC_MODULATION = 1, CC_VOLUME = 7, CC_PAN = 10, CC_EXPRESSION = 11, CC_SUSTAIN = 64,
	CC_VOICE_PROTECT = 112, CC_TIMBRE_PROTECT = 113, CC_BANK = 114,
	CC_RESET_ALL = 121, CC_ALL_NOTES_OFF = 123,
};

#define BNK_PRIORITY  32767
#define PITCH_RANGE   12      /* semitones either way at full bend */
#define DRUM_CHANNEL  9
#define OPL3_SIZE     25      /* the four-operator timbre an OPL3 driver plays */

/* The modulator's register offset for each voice; the carrier's is 3 more. */
static const uint8_t operator_offset[ADL_AIL_VOICES] = { 0, 1, 2, 8, 9, 10, 16, 17, 18 };

/* F-numbers for one octave in sixteenths of a semitone, from C, at the block below the note's
 * octave. An entry with its top bits set is for the block above, at half the F-number. The
 * driver's table is equal-tempered from 689.765, rounded half up. */
static uint16_t freq_table[192];

static void build_freq_table(void)
{
	if (freq_table[0] != 0)
		return;
	for (int i = 0; i < 192; i++) {
		double f = 689.765 * pow(2.0, i / 192.0);

		freq_table[i] = f < 1023.5 ? (uint16_t) floor(f + 0.5) : (uint16_t) (0xfc00 | (uint16_t) floor(f / 2 + 0.5));
	}
}

/* x * y / 128, then one more for any result above zero. */
static uint8_t scale(uint8_t x, uint8_t y)
{
	uint8_t v = (uint8_t) (x * y >> 7);

	return v ? (uint8_t) (v + 1) : 0;
}

/* Every write the driver makes to a voice comes here; the 1991 build leaves out a write that
 * would not change the register. */
static void write_reg(struct adl_ail_opl *d, uint8_t reg, uint8_t value)
{
	if (d->build == ADL_AIL_1991 && d->shadow[reg] == value)
		return;
	d->shadow[reg] = value;
	d->write(d->context, reg, value);
}

/* A little-endian word of the slot's timbre, counted from its size word. The driver read its
 * timbre cache, where a list pointing outside its timbre finds whatever lies next to it; here
 * the bytes outside read as zero. */
static uint16_t timbre_word(const struct adl_ail_slot *s, uint16_t at)
{
	uint16_t next = (uint16_t) (at + 1);
	uint8_t lo = at < s->timbre_size ? s->timbre[at] : 0;
	uint8_t hi = next < s->timbre_size ? s->timbre[next] : 0;

	return (uint16_t) (lo | hi << 8);
}

static void update_voice(struct adl_ail_opl *d, struct adl_ail_slot *s)
{
	uint8_t chan = s->channel & 0x0f, voice = s->voice, op0, op1, volume = 0, update;
	uint16_t fnum;

	if (voice == 0xff)
		return;
	op0 = operator_offset[voice];
	op1 = (uint8_t) (op0 + 3);
	update = s->update;
	s->update = 0;
	if (update & UPDATE_KSLTL)
		volume = scale(scale(d->volume[chan], d->expression[chan]), s->velocity);
	if (update & UPDATE_AVEKM) {
		uint8_t vibrato = d->modulation[chan] >= 64 ? 0x40 : 0;

		write_reg(d, (uint8_t) (0x20 + op0), (uint8_t) ((s->tvfx[TV_MULT0].value >> 12) | vibrato | s->avekm[0]));
		write_reg(d, (uint8_t) (0x20 + op1), (uint8_t) ((s->tvfx[TV_MULT1].value >> 12) | vibrato | s->avekm[1]));
	}
	if (update & UPDATE_KSLTL) {
		uint8_t level0 = (uint8_t) (s->tvfx[TV_LEVEL0].value >> 10);
		uint8_t level1 = (uint8_t) (s->tvfx[TV_LEVEL1].value >> 10);

		/* the operators the timbre marks follow the volume */
		if (s->scaled & 1)
			level0 = (uint8_t) (level0 * volume / 127);
		if (s->scaled & 2)
			level1 = (uint8_t) (level1 * volume / 127);
		write_reg(d, (uint8_t) (0x40 + op0), (uint8_t) ((~level0 & 0x3f) | s->ksl[0]));
		write_reg(d, (uint8_t) (0x40 + op1), (uint8_t) ((~level1 & 0x3f) | s->ksl[1]));
	}
	if (update & UPDATE_ADSR) {
		write_reg(d, (uint8_t) (0x60 + op0), s->ad[0]);
		write_reg(d, (uint8_t) (0x60 + op1), s->ad[1]);
		write_reg(d, (uint8_t) (0x80 + op0), s->sr[0]);
		write_reg(d, (uint8_t) (0x80 + op1), s->sr[1]);
	}
	if (update & UPDATE_WS) {
		write_reg(d, (uint8_t) (0xe0 + op1), (uint8_t) s->tvfx[TV_WAVE].value);
		write_reg(d, (uint8_t) (0xe0 + op0), (uint8_t) (s->tvfx[TV_WAVE].value >> 8));
	}
	if (update & UPDATE_FBC) {
		/* the later build keeps only the connection bit of what a TVFX list set */
		uint8_t connection = d->build == ADL_AIL_1991 ? s->fbc : (uint8_t) (s->fbc & 1);

		write_reg(d, (uint8_t) (0xc0 + voice), (uint8_t) ((s->tvfx[TV_FEEDBACK].value >> 12 & 0x0e) | connection));
	}
	if (!(update & UPDATE_FREQ))
		return;
	if (s->kind == KIND_TVFX_EFFECT) {
		/* an effect's pitch is its own, its block among the B0h bits */
		fnum = (uint16_t) (s->tvfx[TV_FREQ].value >> 6);
	} else if (!(s->block & 0x20)) {
		write_reg(d, (uint8_t) (0xb0 + voice), (uint8_t) (s->b0 & 0xdf));
		return;
	} else {
		int bend = ((d->pitch_msb[s->channel] << 7 | d->pitch_lsb[s->channel]) - 0x2000) >> 5;
		int note = s->note + s->transpose - 12, pitch, octave, block;

		/* into the eight octaves the table covers, by whole octaves */
		while (note < 0)
			note += 12;
		while (note > 95)
			note -= 12;
		pitch = (int16_t) (bend * PITCH_RANGE + (note << 8));
		pitch = (int16_t) (pitch + 8) >> 4;
		while (pitch < 0)
			pitch += 192;
		while (pitch > 96 * 16 - 1)
			pitch -= 192;
		octave = (pitch >> 4) / 12;
		fnum = freq_table[(pitch >> 4) % 12 * 16 + (pitch & 15)];
		block = octave - 1;
		if (fnum & 0x8000)
			block++;
		if (block < 0) {
			block = 0;
			fnum = (uint16_t) (fnum >> 1);
		}
		fnum = (uint16_t) ((fnum & 0x3ff) | block << 10);
	}
	write_reg(d, (uint8_t) (0xa0 + voice), (uint8_t) fnum);
	s->b0 = (uint8_t) (fnum >> 8 | s->block);
	write_reg(d, (uint8_t) (0xb0 + voice), s->b0);
}

/* The slot's voice keys off and is free again. A 14-byte timbre's note ends with it; a TVFX
 * note goes on without a voice until it ends or gets one back. */
static void release_voice(struct adl_ail_opl *d, struct adl_ail_slot *s)
{
	if (s->voice == 0xff)
		return;
	s->block &= 0xdf;
	s->update |= UPDATE_FREQ;
	update_voice(d, s);
	d->voices_used[s->channel]--;
	d->voice_channel[s->voice] = 0xff;
	s->voice = 0xff;
	if (s->kind == KIND_OPL2)
		s->status = SLOT_FREE;
}

static void give_voice(struct adl_ail_opl *d, struct adl_ail_slot *s, uint8_t voice)
{
	s->voice = voice;
	d->voices_used[s->channel]++;
	d->voice_channel[voice] = s->channel;
	s->update = UPDATE_ALL;
}

/* Deals voices to the waiting slots of highest priority, from the sounding slots of lowest. A
 * slot's priority falls with the number of voices its channel already holds. */
static void update_priority(struct adl_ail_opl *d)
{
	int active = 0, high = 0, low = 0;

	for (int i = 0; i < ADL_AIL_SLOTS; i++) {
		struct adl_ail_slot *s = &d->slots[i];
		uint8_t chan = s->channel & 0x0f;
		uint16_t priority;

		if (s->status == SLOT_FREE)
			continue;
		active++;
		priority = d->voice_protect[chan] >= 64 ? 0xffff : s->tvfx[TV_PRIORITY].value;
		s->priority = priority < d->voices_used[chan] ? 0 : (uint16_t) (priority - d->voices_used[chan]);
	}
	/* the 1991 build deals only when there are more notes than voices */
	if (d->build == ADL_AIL_1991 && active <= ADL_AIL_VOICES)
		return;
	for (;;) {
		uint16_t highest = 0, lowest = 0xffff;
		int sounding = 0;
		uint8_t voice;

		for (int i = 0; i < ADL_AIL_SLOTS; i++) {
			struct adl_ail_slot *s = &d->slots[i];

			if (s->status == SLOT_FREE)
				continue;
			if (s->voice == 0xff) {
				if (s->priority >= highest) {
					highest = s->priority;
					high = i;
				}
			} else if (s->priority <= lowest) {
				lowest = s->priority;
				low = i;
				sounding = 1;
			}
		}
		/* the later build also stops at a waiting priority of zero */
		if (highest < lowest || !sounding || (highest == 0 && d->build != ADL_AIL_1991))
			return;
		voice = d->slots[low].voice;
		release_voice(d, &d->slots[low]);
		give_voice(d, &d->slots[high], voice);
		update_voice(d, &d->slots[high]);
		if (--active == 0)
			return;
	}
}

/* The next free voice after the last one looked at (the 1991 build: the first free voice),
 * else the priorities. */
static void assign_voice(struct adl_ail_opl *d, struct adl_ail_slot *s)
{
	uint16_t voice = d->build == ADL_AIL_1991 ? 0xffff : d->rover;

	for (int tries = 0; tries < ADL_AIL_VOICES; tries++) {
		voice = (uint16_t) (voice + 1 == ADL_AIL_VOICES ? 0 : voice + 1);
		if (d->build != ADL_AIL_1991)
			d->rover = voice;
		if (d->voice_channel[voice] != 0xff)
			continue;
		give_voice(d, s, (uint8_t) voice);
		update_voice(d, s);
		return;
	}
	update_priority(d);
}

/* After a note ends: the first slot still waiting gets the first free voice. Its registers
 * are not written here, as the driver did not write them. */
static void switch_voice(struct adl_ail_opl *d)
{
	for (int i = 0; i < ADL_AIL_SLOTS; i++) {
		struct adl_ail_slot *s = &d->slots[i];

		if (s->status == SLOT_FREE || s->voice != 0xff)
			continue;
		for (uint8_t voice = 0; voice < ADL_AIL_VOICES; voice++) {
			if (d->voice_channel[voice] != 0xff)
				continue;
			give_voice(d, s, voice);
			update_priority(d);
			return;
		}
		return;
	}
}

/* ---- Timbres ---- */

/* A 14-byte timbre's registers become the parameters' fixed values. */
static void opl2_start(struct adl_ail_slot *s)
{
	const uint8_t *t = s->timbre;

	s->kind = KIND_OPL2;
	s->block = 0x20;
	s->duration = 0xffff;
	s->tvfx[TV_PRIORITY].value = BNK_PRIORITY;
	s->fbc = t[8] & 1;
	s->tvfx[TV_FEEDBACK].value = (uint16_t) (t[8] << 12);
	s->ksl[0] = t[4] & 0xc0;
	s->tvfx[TV_LEVEL0].value = (uint16_t) ((~t[4] & 0x3f) << 10);
	s->ksl[1] = t[10] & 0xc0;
	s->tvfx[TV_LEVEL1].value = (uint16_t) ((~t[10] & 0x3f) << 10);
	s->avekm[0] = t[3] & 0xf0;
	s->tvfx[TV_MULT0].value = (uint16_t) (t[3] << 12);
	s->avekm[1] = t[9] & 0xf0;
	s->tvfx[TV_MULT1].value = (uint16_t) (t[9] << 12);
	s->ad[0] = t[5];
	s->sr[0] = t[6];
	s->ad[1] = t[11];
	s->sr[1] = t[12];
	s->tvfx[TV_WAVE].value = (uint16_t) (t[13] | t[7] << 8);
	/* the carrier always follows the volume; the modulator too when the two are added */
	s->scaled = (uint8_t) (s->fbc | 2);
	s->update = UPDATE_ALL;
}

/* Starts a TVFX timbre's key-on phase (start values and key-on lists) or, once the slot is
 * marked key-off, its key-off phase (the key-off lists, from the values reached). */
static void tvfx_start(struct adl_ail_slot *s)
{
	uint8_t type = (uint8_t) timbre_word(s, TVFX_TYPE);
	uint16_t carrier = 0xff0f, modulator = 0xff0f;
	int keyoff = s->status == SLOT_KEYOFF;

	s->fbc = 0;
	s->ksl[0] = s->ksl[1] = 0;
	s->scaled = 2;
	s->avekm[0] = s->avekm[1] = 0x20;
	s->kind = type;
	/* key on; an effect starts in block 2 */
	s->block = (uint8_t) (type == KIND_TVFX_INSTRUMENT ? 0x20 : 0x28);
	/* envelopes ({AD, SR} words, carrier first) sit between the parameters and the lists,
	 * when the first list leaves room for them; else the fastest attack and release */
	if ((uint16_t) (timbre_word(s, TVFX_PARAMS + 2) + 2) != TVFX_ENVELOPES) {
		carrier = timbre_word(s, (uint16_t) (TVFX_ENVELOPES + (keyoff ? 4 : 0)));
		modulator = timbre_word(s, (uint16_t) (TVFX_ENVELOPES + (keyoff ? 6 : 2)));
	}
	s->ad[0] = (uint8_t) (modulator >> 8);
	s->sr[0] = (uint8_t) modulator;
	s->ad[1] = (uint8_t) (carrier >> 8);
	s->sr[1] = (uint8_t) carrier;
	if (!keyoff) {
		/* an instrument holds until its note-off; an effect for a time of its own too */
		s->duration = type == KIND_TVFX_INSTRUMENT ? 0xffff : (uint16_t) (timbre_word(s, TVFX_DURATION) + 1);
	}
	for (int i = 0; i < ADL_AIL_TVFX_PARAMS; i++) {
		uint16_t entry = (uint16_t) (TVFX_PARAMS + i * 6);
		struct adl_ail_tvfx *p = &s->tvfx[i];

		/* list offsets count from the byte after the size word */
		if (keyoff) {
			p->pos = (uint16_t) (timbre_word(s, (uint16_t) (entry + 4)) + 2);
		} else {
			p->value = timbre_word(s, entry);
			p->pos = (uint16_t) (timbre_word(s, (uint16_t) (entry + 2)) + 2);
		}
		/* the first refresh reads the lists */
		p->count = 1;
		p->step = 0;
	}
	s->update = UPDATE_ALL;
}

/* Reads a parameter's list up to its next ramp. A jump moves by its operand (from the jump),
 * set-value sets the value, set-bits sets the register bits the parameter goes with; any other
 * word is a ramp of that many refreshes adding the operand each time. A list that runs too many
 * commands without a ramp holds its value from then on. */
static void tvfx_fetch(struct adl_ail_slot *s, int param)
{
	struct adl_ail_tvfx *p = &s->tvfx[param];

	for (int n = 0; n < TVFX_MAX_COMMANDS; n++) {
		uint16_t command = timbre_word(s, p->pos), operand = timbre_word(s, (uint16_t) (p->pos + 2));
		uint8_t high = (uint8_t) (operand >> 8);

		if (command == TVFX_JUMP) {
			p->pos = (uint16_t) (p->pos + operand);
			continue;
		}
		p->pos = (uint16_t) (p->pos + 4);
		if (command == TVFX_SET_VALUE) {
			p->value = operand;
			continue;
		}
		if (command != TVFX_SET_BITS) {
			p->count = command;
			p->step = operand;
			return;
		}
		switch (param) {
		case TV_FREQ:
			/* B0h's top bits: key on, and an effect's block */
			s->block = s->kind == KIND_TVFX_INSTRUMENT ? (uint8_t) (high & 0xe0) : high;
			break;
		case TV_LEVEL0:
			s->ksl[0] = (uint8_t) operand;
			break;
		case TV_LEVEL1:
			s->ksl[1] = (uint8_t) operand;
			break;
		case TV_FEEDBACK:
			s->fbc = high;
			s->scaled = (uint8_t) (high | 2);
			break;
		case TV_MULT0:
			s->avekm[0] = (uint8_t) operand;
			break;
		case TV_MULT1:
			s->avekm[1] = (uint8_t) operand;
			break;
		}
	}
	p->step = 0;
	p->count = 0xffff;
}

/* One refresh of a parameter: the ramp's step, and its list when the ramp is done. */
static void tvfx_step(struct adl_ail_slot *s, int param, uint8_t update)
{
	struct adl_ail_tvfx *p = &s->tvfx[param];

	if (p->step != 0) {
		p->value = (uint16_t) (p->value + p->step);
		s->update |= update;
	}
	if (--p->count == 0) {
		tvfx_fetch(s, param);
		s->update |= update;
	}
}

/* A level steps the same way, but goes to the chip only on the refreshes that send levels,
 * and in the key-off phase one falling through zero stops there. */
static void tvfx_step_level(struct adl_ail_slot *s, int param, uint8_t level_refresh)
{
	struct adl_ail_tvfx *p = &s->tvfx[param];

	if (p->step != 0) {
		uint16_t was = p->value, now = (uint16_t) (was + p->step);

		p->value = now;
		/* the sign changed, and to the step's sign: it went past the end of the range */
		if (s->status == SLOT_KEYOFF && ((now ^ was) & 0x8000) && !((now ^ p->step) & 0x8000))
			p->value = 0;
		s->update |= level_refresh;
	}
	if (--p->count == 0) {
		tvfx_fetch(s, param);
		s->update |= UPDATE_KSLTL;
	}
}

/* The 60 Hz refresh of every TVFX note. */
static void tvfx_refresh(struct adl_ail_opl *d)
{
	d->level_refresh ^= UPDATE_KSLTL;
	for (int i = 0; i < ADL_AIL_SLOTS; i++) {
		struct adl_ail_slot *s = &d->slots[i];
		struct adl_ail_tvfx *priority = &s->tvfx[TV_PRIORITY];

		if (s->status == SLOT_FREE)
			continue;
		/* the 1991 build refreshes every kind but the 14-byte one */
		if (d->build == ADL_AIL_1991 ? s->kind == KIND_OPL2
				: s->kind != KIND_TVFX_INSTRUMENT && s->kind != KIND_TVFX_EFFECT)
			continue;
		tvfx_step(s, TV_FREQ, UPDATE_FREQ);
		tvfx_step(s, TV_FEEDBACK, UPDATE_FBC);
		tvfx_step(s, TV_MULT0, UPDATE_AVEKM);
		tvfx_step(s, TV_MULT1, UPDATE_AVEKM);
		tvfx_step_level(s, TV_LEVEL0, d->level_refresh);
		tvfx_step_level(s, TV_LEVEL1, d->level_refresh);
		tvfx_step(s, TV_WAVE, UPDATE_WS);
		/* the priority has no register */
		priority->value = (uint16_t) (priority->value + priority->step);
		if (--priority->count == 0)
			tvfx_fetch(s, TV_PRIORITY);
		if (s->update & UPDATE_ALL)
			update_voice(d, s);
		if (s->status != SLOT_KEYOFF) {
			if (--s->duration == 0) {
				s->status = SLOT_KEYOFF;
				tvfx_start(s);
			}
		} else if (s->tvfx[TV_LEVEL0].value < 0x400 && s->tvfx[TV_LEVEL1].value < 0x400) {
			/* both levels below one step of the chip's: the note is over */
			release_voice(d, s);
			s->status = SLOT_FREE;
			switch_voice(d);
		}
	}
}

static int find_timbre(const struct adl_ail_opl *d, uint8_t bank, uint8_t patch)
{
	for (int i = 0; i < d->timbre_count; i++)
		if (d->timbres[i].bank == bank && d->timbres[i].patch == patch)
			return i;
	return -1;
}

/* ---- MIDI ---- */

static void note_off(struct adl_ail_opl *d, uint8_t chan, uint8_t key)
{
	for (int i = 0; i < ADL_AIL_SLOTS; i++) {
		struct adl_ail_slot *s = &d->slots[i];

		if (s->status != SLOT_KEYON || s->key != key || s->channel != chan)
			continue;
		if (d->sustain[chan] >= 64) {
			s->sustained = 1;
		} else if (s->kind == KIND_OPL2) {
			release_voice(d, s);
			s->status = SLOT_FREE;
			switch_voice(d);
		} else {
			/* a TVFX note goes into its key-off phase at the next refresh */
			s->duration = 1;
		}
	}
}

static void note_on(struct adl_ail_opl *d, uint8_t chan, uint8_t key, uint8_t velocity)
{
	int index = d->channel_timbre[chan], i;
	const uint8_t *t;
	uint16_t size;
	struct adl_ail_slot *s;

	if (chan == DRUM_CHANNEL) {
		if (d->drum_timbre[key] < 0)
			d->drum_timbre[key] = (int16_t) find_timbre(d, 127, key);
		index = d->drum_timbre[key];
	}
	if (index < 0)
		return;
	t = d->timbres[index].data;
	size = (uint16_t) (t[0] | t[1] << 8);
	if (size == OPL3_SIZE || size < 4) {
		d->dropped++;
		return;
	}
	for (i = 0; i < ADL_AIL_SLOTS && d->slots[i].status != SLOT_FREE; i++)
		;
	if (i == ADL_AIL_SLOTS)
		return;
	s = &d->slots[i];
	s->channel = chan;
	s->key = key;
	if (chan == DRUM_CHANNEL) {
		s->note = t[2];
		s->transpose = 0;
	} else {
		s->note = key;
		s->transpose = (int8_t) t[2];
	}
	/* velocity in sixteen steps from 82 to 127 */
	s->velocity = (uint8_t) (82 + 3 * (velocity >> 3));
	s->timbre = t;
	s->timbre_size = size;
	s->status = SLOT_KEYON;
	s->sustained = 0;
	if (size == 14) {
		opl2_start(s);
	} else {
		d->tvfx_notes++;
		tvfx_start(s);
	}
	s->voice = 0xff;
	assign_voice(d, s);
}

/* Lets go of the notes held by the pedal, by the note they sound. */
static void release_sustain(struct adl_ail_opl *d, uint8_t chan)
{
	for (int i = 0; i < ADL_AIL_SLOTS; i++) {
		struct adl_ail_slot *s = &d->slots[i];

		if (s->status != SLOT_FREE && s->channel == chan && s->sustained)
			note_off(d, chan, s->note);
	}
}

static void flag_updates(struct adl_ail_opl *d, uint8_t chan, uint8_t flags)
{
	for (int i = 0; i < ADL_AIL_SLOTS; i++) {
		struct adl_ail_slot *s = &d->slots[i];

		if (s->status == SLOT_FREE || s->channel != chan)
			continue;
		s->update |= flags;
		update_voice(d, s);
	}
}

static void controller(struct adl_ail_opl *d, uint8_t chan, uint8_t number, uint8_t value)
{
	switch (number) {
	case CC_BANK:
		d->bank[chan] = value;
		break;
	case CC_VOICE_PROTECT:
		d->voice_protect[chan] = value;
		break;
	case CC_TIMBRE_PROTECT:
		/* keeps a timbre in the driver's cache; every timbre stays installed here */
		break;
	case CC_MODULATION:
		d->modulation[chan] = value;
		flag_updates(d, chan, UPDATE_AVEKM);
		break;
	case CC_VOLUME:
		d->volume[chan] = value;
		flag_updates(d, chan, UPDATE_KSLTL);
		break;
	case CC_EXPRESSION:
		d->expression[chan] = value;
		flag_updates(d, chan, UPDATE_KSLTL);
		break;
	case CC_PAN:
		/* one chip has no stereo; the driver still refreshed the levels */
		d->pan[chan] = value;
		flag_updates(d, chan, UPDATE_KSLTL);
		break;
	case CC_SUSTAIN:
		d->sustain[chan] = value;
		if (value < 64)
			release_sustain(d, chan);
		break;
	case CC_RESET_ALL:
		/* the 1991 build leaves the pedal where it is */
		if (d->build != ADL_AIL_1991)
			d->sustain[chan] = 0;
		release_sustain(d, chan);
		d->modulation[chan] = 0;
		d->expression[chan] = 127;
		d->pitch_lsb[chan] = 0x00;
		d->pitch_msb[chan] = 0x40;
		flag_updates(d, chan, UPDATE_AVEKM | UPDATE_KSLTL | UPDATE_FREQ);
		break;
	case CC_ALL_NOTES_OFF:
		for (int i = 0; i < ADL_AIL_SLOTS; i++) {
			struct adl_ail_slot *s = &d->slots[i];

			if (s->status == SLOT_KEYON && s->channel == chan)
				note_off(d, chan, s->note);
		}
		break;
	}
}

void adl_ail_opl_midi(struct adl_ail_opl *d, uint8_t status, uint8_t data1, uint8_t data2)
{
	uint8_t chan = status & 0x0f;

	data1 &= 0x7f;
	data2 &= 0x7f;
	switch (status & 0xf0) {
	case 0x90:
		/* the driver plays channels 2 to 10 */
		if (chan < 1 || chan > 9)
			return;
		if (data2 != 0)
			note_on(d, chan, data1, data2);
		else
			note_off(d, chan, data1);
		break;
	case 0x80:
		note_off(d, chan, data1);
		break;
	case 0xb0:
		controller(d, chan, data1, data2);
		break;
	case 0xc0:
		d->program[chan] = data1;
		d->channel_timbre[chan] = (int16_t) find_timbre(d, d->bank[chan], data1);
		break;
	case 0xe0:
		d->pitch_lsb[chan] = data1;
		d->pitch_msb[chan] = data2;
		flag_updates(d, chan, UPDATE_FREQ);
		break;
	}
}

void adl_ail_opl_serve(struct adl_ail_opl *d)
{
	/* TVFX notes are refreshed at 60 Hz, voices re-dealt five times a second */
	d->tvfx_clock += 60;
	if (d->tvfx_clock >= ADL_AIL_RATE) {
		d->tvfx_clock -= ADL_AIL_RATE;
		tvfx_refresh(d);
	}
	d->priority_clock += 5;
	if (d->priority_clock >= ADL_AIL_RATE) {
		d->priority_clock -= ADL_AIL_RATE;
		update_priority(d);
	}
}

int adl_ail_opl_tvfx_busy(const struct adl_ail_opl *d)
{
	int busy = 0;

	for (int i = 0; i < ADL_AIL_SLOTS; i++)
		busy += d->slots[i].status != SLOT_FREE && d->slots[i].kind != KIND_OPL2;
	return busy;
}

int adl_ail_opl_install(struct adl_ail_opl *d, uint8_t bank, uint8_t patch, const uint8_t *timbre)
{
	int index = find_timbre(d, bank, patch);

	if (index < 0) {
		if (d->timbre_count == ADL_AIL_TIMBRES)
			return 0;
		index = d->timbre_count++;
		d->timbres[index].bank = bank;
		d->timbres[index].patch = patch;
		d->timbres[index].data = timbre;
	}
	for (int chan = 0; chan < ADL_AIL_CHANNELS; chan++)
		if (d->program[chan] == patch && d->bank[chan] == bank)
			d->channel_timbre[chan] = (int16_t) index;
	return 1;
}

int adl_ail_opl_installed(const struct adl_ail_opl *d, uint8_t bank, uint8_t patch)
{
	return find_timbre(d, bank, patch) >= 0;
}

void adl_ail_opl_init(struct adl_ail_opl *d, enum adl_ail_build build, adl_opl_write_fn *write,
	void *context)
{
	build_freq_table();
	memset(d, 0, sizeof *d);
	d->write = write;
	d->context = context;
	d->build = build;
	/* The driver's reset: every register from 01h to F5h, with wave select enabled, the timers
	 * masked, every operator silent (MULT 1, TL 63, the fastest envelope, RR 15) and deep
	 * vibrato and tremolo. Every one is written, whatever the build. */
	for (int reg = 0x01; reg <= 0xf5; reg++) {
		uint8_t value = 0;

		if (reg == 0x01)
			value = 0x20;
		else if (reg == 0x04)
			value = 0x60;
		else if (reg >= 0x20 && reg <= 0x35)
			value = 0x01;
		else if (reg >= 0x40 && reg <= 0x55)
			value = 0x3f;
		else if (reg >= 0x60 && reg <= 0x75)
			value = 0xff;
		else if (reg >= 0x80 && reg <= 0x95)
			value = 0x0f;
		else if (reg == 0xbd)
			value = 0xc0;
		d->shadow[reg] = value;
		d->write(d->context, (uint8_t) reg, value);
	}
	for (int i = 0; i < ADL_AIL_SLOTS; i++)
		d->slots[i].voice = 0xff;
	memset(d->voice_channel, 0xff, sizeof d->voice_channel);
	memset(d->program, 0xff, sizeof d->program);
	for (int i = 0; i < ADL_AIL_CHANNELS; i++)
		d->channel_timbre[i] = -1;
	for (int i = 0; i < 128; i++)
		d->drum_timbre[i] = -1;
	d->rover = 0xffff;
}
