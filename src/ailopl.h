/* An OPL2 synthesizer that behaves as the Miles AIL 2.x XMIDI driver for the Ad Lib does
 * (ADLIB.ADV), so songs written for it come out with the same voices, levels and pitches.
 *
 * It takes channel messages and the driver's 120 Hz service, and hands out register writes.
 * Sixteen note slots share the chip's nine voices: a note takes a free voice if there is one,
 * otherwise priorities decide, and every fifth of a second the driver re-deals voices to the
 * channels using fewest. Only MIDI channels 2 to 10 (1 to 9 counted from zero) sound; channel
 * 10 is the drum kit, bank 127.
 *
 * Timbres are the 14-byte OPL2 kind or Origin's time-variant ones (TVFX, gtl.h). A TVFX timbre
 * drives eight parameters (frequency, the two operators' levels, priority, feedback, the two
 * multipliers, the wave selects) from small command lists, one set for the key-on phase and
 * one for the key-off phase, stepped at 60 Hz. Its levels go to the chip on every other step,
 * its priority takes part in voice stealing, and its note lasts until both levels have fallen
 * to nothing after key-off; an effect also ends its key-on phase by itself after a set time.
 * A 25-byte OPL3 timbre, or one too short for its kind, is not played: notes on it are counted.
 *
 * Two builds of the driver are modelled. The later 2.x build is the default. The 1991 build
 * (Ultima VII's intro and ending, Serpent Isle) skips voice register writes that would not
 * change the register, searches voices from the first every time, re-deals voices only when
 * more notes are playing than there are voices, keeps the whole feedback byte a TVFX list sets,
 * and leaves the sustain pedal alone on a reset of all controllers.
 */
#ifndef ADL_AILOPL_H
#define ADL_AILOPL_H

#include <stdint.h>

#define ADL_AIL_CHANNELS 16
#define ADL_AIL_SLOTS    16
#define ADL_AIL_VOICES   9
#define ADL_AIL_TIMBRES  192
#define ADL_AIL_RATE     120   /* services a second */
#define ADL_AIL_TVFX_PARAMS 8

enum adl_ail_build {
	ADL_AIL_LATER,   /* the 2.x driver most games ship */
	ADL_AIL_1991,    /* the 1991 driver */
};

typedef void adl_opl_write_fn(void *context, uint8_t reg, uint8_t value);

/* A TVFX parameter: its value, and the ramp its command list is on. */
struct adl_ail_tvfx {
	uint16_t value;
	uint16_t step;      /* added at each refresh */
	uint16_t count;     /* refreshes left in the ramp */
	uint16_t pos;       /* the next command, in bytes from the start of the timbre */
};

struct adl_ail_slot {
	uint8_t status;           /* free, key on, key off (a TVFX note's release) */
	uint8_t kind;             /* 14-byte, TVFX instrument (pitch from the note), TVFX effect */
	uint8_t voice;            /* 0xff while it has none */
	uint8_t channel, key;     /* the note-on's channel and note number */
	uint8_t note;             /* the note it sounds: key, or a drum timbre's own note */
	int8_t transpose;
	uint8_t velocity;         /* after the driver's velocity curve */
	uint8_t sustained;        /* released while the sustain pedal was down */
	uint8_t update;           /* registers still to write */
	uint8_t block;            /* B0h bits besides the F-number: key on, and an effect's block */
	uint8_t b0;               /* the last B0h value made */
	uint16_t priority;        /* for voice stealing */
	uint16_t duration;        /* refreshes left in a TVFX key-on phase */
	/* register bits the parameters leave alone: 20h's top nibble, 40h's KSL, the envelope,
	 * C0h's connection bit, and which operators follow the volume (bit 0 the modulator) */
	uint8_t avekm[2], ksl[2], ad[2], sr[2], fbc, scaled;
	struct adl_ail_tvfx tvfx[ADL_AIL_TVFX_PARAMS];
	const uint8_t *timbre;    /* size word first */
	uint16_t timbre_size;
};

struct adl_ail_opl {
	adl_opl_write_fn *write;
	void *context;
	enum adl_ail_build build;

	struct {
		uint8_t bank, patch;
		const uint8_t *data;
	} timbres[ADL_AIL_TIMBRES];
	int timbre_count;

	struct adl_ail_slot slots[ADL_AIL_SLOTS];
	uint8_t voice_channel[ADL_AIL_VOICES];  /* 0xff when free */
	uint16_t rover;                         /* where the last free-voice search stopped */
	uint16_t priority_clock, tvfx_clock;
	uint8_t level_refresh;                  /* TVFX levels go out on every other refresh */
	uint8_t shadow[256];                    /* the registers as last written */

	uint8_t volume[ADL_AIL_CHANNELS], expression[ADL_AIL_CHANNELS];
	uint8_t modulation[ADL_AIL_CHANNELS], sustain[ADL_AIL_CHANNELS];
	uint8_t pan[ADL_AIL_CHANNELS], voice_protect[ADL_AIL_CHANNELS];
	uint8_t pitch_lsb[ADL_AIL_CHANNELS], pitch_msb[ADL_AIL_CHANNELS];
	uint8_t bank[ADL_AIL_CHANNELS], program[ADL_AIL_CHANNELS];
	int16_t channel_timbre[ADL_AIL_CHANNELS];   /* an index into timbres, or -1 */
	int16_t drum_timbre[128];
	uint8_t voices_used[ADL_AIL_CHANNELS];

	unsigned long tvfx_notes;   /* notes played on TVFX timbres */
	unsigned long dropped;      /* notes not played: OPL3 or broken timbres */
};

/* Resets the chip as the driver did and makes every channel empty; nothing is installed. */
void adl_ail_opl_init(struct adl_ail_opl *d, enum adl_ail_build build, adl_opl_write_fn *write,
	void *context);
/* Makes a timbre (size word first) playable; channels already set to it pick it up. The data
 * must outlive the driver. Returns 0 when the driver's table is full. */
int adl_ail_opl_install(struct adl_ail_opl *d, uint8_t bank, uint8_t patch, const uint8_t *timbre);
int adl_ail_opl_installed(const struct adl_ail_opl *d, uint8_t bank, uint8_t patch);
/* A channel message: note on and off, controller, program change, pitch bend. */
void adl_ail_opl_midi(struct adl_ail_opl *d, uint8_t status, uint8_t data1, uint8_t data2);
/* The driver's own part of the 120 Hz service, after the sequencer's. */
void adl_ail_opl_serve(struct adl_ail_opl *d);
/* Notes still sounding or releasing on TVFX timbres, which only the service ends. */
int adl_ail_opl_tvfx_busy(const struct adl_ail_opl *d);

#endif
