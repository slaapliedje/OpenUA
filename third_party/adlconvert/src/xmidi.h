/* Miles XMIDI (.XMI): the extended MIDI of the Audio Interface Library.
 *
 * A file is an IFF tree: FORM XDIR (INFO: the number of songs) then CAT XMID holding a
 * FORM XMID for each song, or a single FORM XMID alone. A song's FORM holds TIMB (the timbres
 * it needs, as {patch, bank} pairs after a little-endian count), sometimes RBRN (branch
 * points), and EVNT, its events. IFF lengths are big-endian.
 *
 * The events are MIDI without running status and without note-offs: a byte below 80h waits
 * that many 120 Hz intervals, and a note-on carries its length in intervals as a MIDI
 * variable-length number after the velocity. Tempo meta events do not change the playing
 * speed. Controllers 116 and 117 make FOR and NEXT loops: 116's value is the count (0 for
 * ever), and 117 with a value of 64 or more goes back to the matching 116. Controller 110
 * locks a channel: the song's channel plays on one of the driver's channels 2 to 9 (the one
 * with fewest notes), and the song's own events for that channel are dropped until 110 goes
 * below 64 again; 111 protects a channel from being locked.
 */
#ifndef ADL_XMIDI_H
#define ADL_XMIDI_H

#include <stddef.h>
#include <stdint.h>

#include "ailopl.h"
#include "gtl.h"
#include "stream.h"

struct adl_xmi_song {
	const uint8_t *timb;     /* {patch, bank} pairs, or NULL */
	size_t timb_count;
	const uint8_t *events;
	size_t events_size;
};

struct adl_xmi {
	uint8_t *file;
	struct adl_xmi_song *songs;
	size_t count;
};

/* Copies the file. Returns 1, or 0 with a message in err; free it either way. */
int adl_xmi_parse(const uint8_t *data, size_t size, struct adl_xmi *xmi, char *err, size_t errlen);
void adl_xmi_free(struct adl_xmi *xmi);

struct adl_xmi_options {
	/* Times through a loop that repeats for ever before the song stops (at least 1). The
	 * stream's loop points mark the last time through. */
	unsigned loops;
	/* Longest song played, in seconds (0: 30 minutes). */
	unsigned max_seconds;
	/* Which build of the AIL Ad Lib driver to play it as (the later 2.x one by default). */
	enum adl_ail_build build;
};

struct adl_xmi_report {
	unsigned notes;              /* note-ons played */
	unsigned missing_timbres;    /* TIMB entries the bank lacks */
	int whole_bank;              /* the song has no TIMB list, so every timbre was installed */
	unsigned long tvfx_notes;    /* notes played on TVFX timbres */
	unsigned long dropped;       /* notes on timbres the driver cannot play (OPL3) */
	int looped;                  /* stopped at a loop that repeats for ever */
};

/* Plays a song through the AIL Ad Lib driver (ailopl.h) with the timbres it asks for from the
 * bank, recording the driver's register writes. When a song that does not loop ends, the
 * driver goes on being served until its TVFX notes have died away (at most ten seconds).
 * Returns 1, or 0 with a message in err; the stream is initialised here and must be freed
 * either way. */
int adl_xmi_play(const struct adl_xmi_song *song, const struct adl_gtl *bank,
	const struct adl_xmi_options *options, struct adl_stream *s, struct adl_xmi_report *report,
	char *err, size_t errlen);

#endif
