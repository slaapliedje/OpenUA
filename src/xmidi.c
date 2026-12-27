#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ailopl.h"
#include "xmidi.h"

static int fail(char *err, size_t errlen, const char *format, ...)
{
	va_list args;

	va_start(args, format);
	vsnprintf(err, errlen, format, args);
	va_end(args);
	return 0;
}

static uint32_t be32(const uint8_t *p)
{
	return (uint32_t) p[0] << 24 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 8 | p[3];
}

/* ---- The container ---- */

static int add_song(struct adl_xmi *xmi, const uint8_t *form, size_t size, char *err, size_t errlen)
{
	struct adl_xmi_song song = { 0 }, *grown;

	for (size_t at = 12; at + 8 <= size; ) {
		const uint8_t *chunk = form + at;
		size_t length = be32(chunk + 4);

		if (length > size - at - 8)
			return fail(err, errlen, "song %zu: %.4s chunk runs past its FORM", xmi->count, chunk);
		if (memcmp(chunk, "TIMB", 4) == 0 && length >= 2) {
			size_t count = (size_t) (chunk[8] | chunk[9] << 8);

			if (2 + count * 2 > length)
				return fail(err, errlen, "song %zu: TIMB lists more timbres than it holds", xmi->count);
			song.timb = chunk + 10;
			song.timb_count = count;
		} else if (memcmp(chunk, "EVNT", 4) == 0) {
			song.events = chunk + 8;
			song.events_size = length;
		}
		at += 8 + length;
	}
	if (song.events == NULL)
		return fail(err, errlen, "song %zu has no EVNT chunk", xmi->count);
	grown = realloc(xmi->songs, (xmi->count + 1) * sizeof *grown);
	if (grown == NULL)
		return fail(err, errlen, "out of memory");
	xmi->songs = grown;
	xmi->songs[xmi->count++] = song;
	return 1;
}

/* Walks a list of chunks, taking each FORM XMID as a song and looking inside other groups. */
static int walk(struct adl_xmi *xmi, const uint8_t *p, size_t size, int depth, char *err, size_t errlen)
{
	for (size_t at = 0; at + 8 <= size; ) {
		const uint8_t *chunk = p + at;
		size_t length = be32(chunk + 4);
		int group = memcmp(chunk, "FORM", 4) == 0 || memcmp(chunk, "CAT ", 4) == 0
			|| memcmp(chunk, "LIST", 4) == 0;

		if (length > size - at - 8)
			return fail(err, errlen, "%.4s chunk runs past the end of the file", chunk);
		if (group && length >= 4) {
			if (memcmp(chunk, "FORM", 4) == 0 && memcmp(chunk + 8, "XMID", 4) == 0) {
				if (!add_song(xmi, chunk, length + 8, err, errlen))
					return 0;
			} else if (depth < 4 && !walk(xmi, chunk + 12, length - 4, depth + 1, err, errlen)) {
				return 0;
			}
		}
		at += 8 + length;
	}
	return 1;
}

int adl_xmi_parse(const uint8_t *data, size_t size, struct adl_xmi *xmi, char *err, size_t errlen)
{
	memset(xmi, 0, sizeof *xmi);
	if (size < 12 || (memcmp(data, "FORM", 4) != 0 && memcmp(data, "CAT ", 4) != 0))
		return fail(err, errlen, "not an XMIDI file");
	if ((xmi->file = malloc(size)) == NULL)
		return fail(err, errlen, "out of memory");
	memcpy(xmi->file, data, size);
	if (!walk(xmi, xmi->file, size, 0, err, errlen))
		return 0;
	if (xmi->count == 0)
		return fail(err, errlen, "no FORM XMID in the file");
	return 1;
}

void adl_xmi_free(struct adl_xmi *xmi)
{
	free(xmi->file);
	free(xmi->songs);
	memset(xmi, 0, sizeof *xmi);
}

/* ---- The sequencer ---- */

#define QUEUE     32    /* notes waiting for their ends */
#define FOR_NEST  4
#define CHANNELS  16
#define DRAIN_SECONDS 10  /* longest wait for TVFX notes to die away after the end */

/* A channel's lock state, kept by the driver's channel number. */
#define LOCKED          0x80
#define LOCK_PROTECTED  0x40

enum {
	CC_MODULATION = 1, CC_VOLUME = 7, CC_PAN = 10, CC_EXPRESSION = 11, CC_SUSTAIN = 64,
	CC_CHANNEL_LOCK = 110, CC_CHANNEL_PROTECT = 111, CC_VOICE_PROTECT = 112, CC_BANK = 114,
	CC_INDIRECT = 115, CC_FOR = 116, CC_NEXT = 117, CC_CLEAR_BEAT = 118, CC_CALLBACK = 119,
	CC_ALL_NOTES_OFF = 123,
};

/* The controllers the sequencer remembers for every channel, in the order it gives them back
 * to a channel a lock lets go, and what it starts each playing channel at. */
enum { R_VOLUME, R_MODULATION, R_PAN, R_EXPRESSION, R_SUSTAIN, R_BANK, R_LOCK, R_PROTECT,
	R_VOICE_PROTECT, REMEMBERED };
static const uint8_t remembered[REMEMBERED] = {
	CC_VOLUME, CC_MODULATION, CC_PAN, CC_EXPRESSION, CC_SUSTAIN, CC_BANK, CC_CHANNEL_LOCK,
	CC_CHANNEL_PROTECT, CC_VOICE_PROTECT,
};
static const uint8_t remembered_start[REMEMBERED] = { 127, 0, 64, 127, 0, 0, 0, 0, 0 };

struct player {
	const struct adl_xmi_song *song;
	const struct adl_xmi_options *options;
	struct adl_stream *s;
	struct adl_xmi_report *report;
	struct adl_ail_opl driver;
	uint64_t now;
	int out_of_memory;

	size_t next;
	int interval;
	int ended;
	struct {
		int8_t channel;           /* the song's channel; -1 when free */
		uint8_t key;
		int32_t left;
	} queue[QUEUE];
	int queued;
	/* Channel locks: a song locks one of the driver's channels 2 to 9 for one of its own, and
	 * the song's events on the locked channel's own number are dropped until it lets go. */
	uint8_t map[CHANNELS];       /* the song's channels to the driver's */
	uint8_t lock[CHANNELS];
	uint8_t sounding[CHANNELS];  /* notes playing on each of the driver's channels */
	/* the last value of each remembered controller, program and pitch, from the start or the
	 * song (what a released channel gets back), and the song's own controllers (what its end
	 * lets go); -1 for none */
	int16_t last[REMEMBERED][CHANNELS], last_program[CHANNELS];
	int16_t last_pitch_lsb[CHANNELS], last_pitch_msb[CHANNELS];
	int16_t song_control[REMEMBERED][CHANNELS];
	struct {
		int count;                /* -1 when unused, 0 for ever */
		size_t start;             /* the FOR event */
		unsigned passes;
		uint64_t pass_start;
	} loops[FOR_NEST];
};

static void record(void *context, uint8_t reg, uint8_t value)
{
	struct player *p = context;

	if (!adl_stream_add(p->s, p->now, reg, value))
		p->out_of_memory = 1;
}

static void send(struct player *p, uint8_t status, uint8_t data1, uint8_t data2)
{
	adl_ail_opl_midi(&p->driver, status, data1, data2);
}

/* Ends a queued note, on whichever of the driver's channels its channel maps to now. */
static void end_note(struct player *p, int i)
{
	uint8_t chan = p->map[(uint8_t) p->queue[i].channel];

	p->queue[i].channel = -1;
	p->sounding[chan]--;
	send(p, (uint8_t) (0x80 | chan), p->queue[i].key, 0);
	p->queued--;
}

static void end_notes(struct player *p)
{
	for (int i = 0; i < QUEUE; i++)
		if (p->queue[i].channel >= 0)
			end_note(p, i);
	p->queued = 0;
}

static void end_channel_notes(struct player *p, uint8_t chan)
{
	if (p->queued == 0)
		return;
	for (int i = 0; i < QUEUE; i++)
		if (p->queue[i].channel == (int8_t) chan)
			end_note(p, i);
}

/* Takes the driver's channel from 2 to 9 with the fewest notes playing (the highest on a tie)
 * that is neither locked nor protected, else one that is only protected. Returns it counted
 * from 1, or 0. */
static int lock_channel(struct player *p)
{
	uint8_t mask = LOCKED | LOCK_PROTECTED, fewest = 0xff;
	int found = -1;

	for (;;) {
		for (int chan = 8; chan >= 1; chan--) {
			if ((p->lock[chan] & mask) || p->sounding[chan] >= fewest)
				continue;
			fewest = p->sounding[chan];
			found = chan;
		}
		if (found >= 0)
			break;
		if (mask == LOCKED)
			return 0;
		mask = LOCKED;
	}
	send(p, (uint8_t) (0xb0 | found), CC_SUSTAIN, 0);
	end_channel_notes(p, (uint8_t) found);
	p->sounding[found] = 0;
	p->lock[found] |= LOCKED;
	return found + 1;
}

/* Lets go of a locked channel (counted from 1): it falls silent and gets back what it had. */
static void release_channel(struct player *p, int channel)
{
	uint8_t chan = (uint8_t) (channel - 1);

	if (channel < 1 || channel > CHANNELS || !(p->lock[chan] & LOCKED))
		return;
	p->lock[chan] &= (uint8_t) ~LOCKED;
	p->sounding[chan] = 0;
	send(p, (uint8_t) (0xb0 | chan), CC_SUSTAIN, 0);
	send(p, (uint8_t) (0xb0 | chan), CC_ALL_NOTES_OFF, 0);
	for (int i = 0; i < REMEMBERED; i++)
		if (p->last[i][chan] >= 0)
			send(p, (uint8_t) (0xb0 | chan), remembered[i], (uint8_t) p->last[i][chan]);
	if (p->last_program[chan] >= 0)
		send(p, (uint8_t) (0xc0 | chan), (uint8_t) p->last_program[chan], 0);
	if (p->last_pitch_lsb[chan] >= 0 && p->last_pitch_msb[chan] >= 0)
		send(p, (uint8_t) (0xe0 | chan), (uint8_t) p->last_pitch_lsb[chan], (uint8_t) p->last_pitch_msb[chan]);
}

/* At its end-of-track event the sequencer lets go of the pedals, locks, lock protection and
 * voice protection the song left on. */
static void end_track(struct player *p)
{
	for (uint8_t chan = 0; chan < CHANNELS; chan++) {
		if (p->song_control[R_SUSTAIN][chan] >= 64) {
			p->last[R_SUSTAIN][chan] = 0;
			send(p, (uint8_t) (0xb0 | chan), CC_SUSTAIN, 0);
		}
		if (p->song_control[R_LOCK][chan] >= 64) {
			end_channel_notes(p, chan);
			release_channel(p, p->map[chan] + 1);
			p->map[chan] = chan;
		}
		if (p->song_control[R_PROTECT][chan] >= 64)
			p->lock[chan] &= (uint8_t) ~LOCK_PROTECTED;
		if (p->song_control[R_VOICE_PROTECT][chan] >= 64)
			send(p, (uint8_t) (0xb0 | chan), CC_VOICE_PROTECT, 0);
	}
}

static int read_number(const uint8_t *events, size_t size, size_t *at, uint32_t *value)
{
	*value = 0;
	for (int i = 0; i < 4; i++) {
		if (*at >= size)
			return 0;
		*value = *value << 7 | (events[*at] & 0x7f);
		if (!(events[(*at)++] & 0x80))
			return 1;
	}
	return 0;
}

static void loop_controller(struct player *p, uint8_t number, uint8_t value, size_t event)
{
	int i;

	if (number == CC_FOR) {
		for (i = 0; i < FOR_NEST && p->loops[i].count != -1; i++)
			;
		if (i == FOR_NEST)
			return;
		p->loops[i].count = value;
		p->loops[i].start = event;
		p->loops[i].passes = 0;
		p->loops[i].pass_start = p->now;
		return;
	}
	if (value < 64)
		return;
	for (i = FOR_NEST - 1; i >= 0 && p->loops[i].count == -1; i--)
		;
	if (i < 0)
		return;
	if (p->loops[i].count != 0) {
		if (--p->loops[i].count == 0) {
			p->loops[i].count = -1;
			return;
		}
	} else if (++p->loops[i].passes >= p->options->loops) {
		/* a loop for ever: the last time through is the stream's loop */
		p->s->loop_start = p->loops[i].pass_start;
		p->s->loop_end = p->now;
		p->report->looped = 1;
		p->ended = 1;
		return;
	} else {
		p->loops[i].pass_start = p->now;
	}
	/* on from the event after the FOR */
	p->next = p->loops[i].start + 3;
}

/* A controller event on one of the song's channels. */
static void control(struct player *p, uint8_t chan, uint8_t number, uint8_t value, size_t event)
{
	for (int i = 0; i < REMEMBERED; i++) {
		if (remembered[i] == number) {
			p->last[i][chan] = value;
			p->song_control[i][chan] = value;
		}
	}
	switch (number) {
	case CC_FOR:
	case CC_NEXT:
		loop_controller(p, number, value, event);
		return;
	case CC_CHANNEL_PROTECT:
		if (value >= 64)
			p->lock[chan] |= LOCK_PROTECTED;
		else
			p->lock[chan] &= (uint8_t) ~LOCK_PROTECTED;
		return;
	case CC_CHANNEL_LOCK:
		if (value >= 64) {
			int locked = lock_channel(p);

			p->map[chan] = locked ? (uint8_t) (locked - 1) : chan;
		} else {
			end_channel_notes(p, chan);
			release_channel(p, p->map[chan] + 1);
			p->map[chan] = chan;
		}
		return;
	case CC_INDIRECT:
	case CC_CLEAR_BEAT:
	case CC_CALLBACK:
		/* for programs that feed the song controller values or follow its beats */
		return;
	}
	if (p->lock[chan] & LOCKED)
		return;
	send(p, (uint8_t) (0xb0 | p->map[chan]), number, value);
}

/* Plays events up to the next wait. Returns 0 on a malformed event, with a message. */
static int play_events(struct player *p, char *err, size_t errlen)
{
	const uint8_t *e = p->song->events;
	size_t size = p->song->events_size;

	while (!p->ended) {
		size_t at = p->next;
		uint8_t status, chan;
		uint32_t length;

		if (at >= size) {
			/* a song without an end-of-track event ends here */
			p->ended = 1;
			break;
		}
		status = e[at];
		chan = status & 0x0f;
		if (status < 0x80) {
			p->interval = status;
			p->next = at + 1;
			return 1;
		}
		switch (status & 0xf0) {
		case 0xf0:
			if (status == 0xff) {
				size_t data = at + 2;

				if (data > size || !read_number(e, size, &data, &length) || length > size - data)
					return fail(err, errlen, "meta event at %zu is cut short", at);
				if (e[at + 1] == 0x2f) {
					end_track(p);
					p->ended = 1;
				}
				p->next = data + length;
			} else {
				size_t data = at + 1;

				if (!read_number(e, size, &data, &length) || length > size - data)
					return fail(err, errlen, "system exclusive at %zu is cut short", at);
				p->next = data + length;
			}
			break;
		case 0xc0:
		case 0xd0:
			if (at + 2 > size)
				return fail(err, errlen, "event at %zu is cut short", at);
			if ((status & 0xf0) == 0xc0)
				p->last_program[chan] = e[at + 1];
			if (!(p->lock[chan] & LOCKED))
				send(p, (uint8_t) ((status & 0xf0) | p->map[chan]), e[at + 1], 0);
			p->next = at + 2;
			break;
		case 0xa0:
		case 0xe0:
			if (at + 3 > size)
				return fail(err, errlen, "event at %zu is cut short", at);
			if ((status & 0xf0) == 0xe0) {
				p->last_pitch_lsb[chan] = e[at + 1];
				p->last_pitch_msb[chan] = e[at + 2];
			}
			if (!(p->lock[chan] & LOCKED))
				send(p, (uint8_t) ((status & 0xf0) | p->map[chan]), e[at + 1], e[at + 2]);
			p->next = at + 3;
			break;
		case 0xb0:
			if (at + 3 > size)
				return fail(err, errlen, "event at %zu is cut short", at);
			p->next = at + 3;
			control(p, chan, e[at + 1], e[at + 2], at);
			break;
		default: {
			/* a note-on and its length; a full queue loses its first note's end */
			size_t data = at + 3;
			uint32_t duration;
			int slot;

			if (data > size || !read_number(e, size, &data, &duration))
				return fail(err, errlen, "note at %zu is cut short", at);
			p->next = data;
			if (p->lock[chan] & LOCKED)
				break;
			for (slot = 0; slot < QUEUE && p->queue[slot].channel >= 0; slot++)
				;
			if (slot == QUEUE)
				slot = 0;
			else
				p->queued++;
			p->queue[slot].channel = (int8_t) chan;
			p->queue[slot].key = e[at + 1];
			p->queue[slot].left = (int32_t) duration - 1;
			p->sounding[p->map[chan]]++;
			send(p, (uint8_t) (0x90 | p->map[chan]), e[at + 1], e[at + 2]);
			p->report->notes++;
			break;
		}
		}
	}
	return 1;
}

/* What the sequencer sends every playing channel when it starts. */
static void start_channels(struct player *p)
{
	/* the MT-32's default parts, which the AIL sets on every driver */
	static const uint8_t programs[8] = { 68, 48, 95, 78, 41, 3, 110, 122 };

	for (uint8_t chan = 0; chan < CHANNELS; chan++) {
		p->map[chan] = chan;
		p->last_program[chan] = p->last_pitch_lsb[chan] = p->last_pitch_msb[chan] = -1;
		for (int i = 0; i < REMEMBERED; i++)
			p->last[i][chan] = p->song_control[i][chan] = -1;
	}
	for (int i = 0; i < REMEMBERED; i++) {
		for (uint8_t chan = 1; chan <= 9; chan++) {
			p->last[i][chan] = remembered_start[i];
			send(p, (uint8_t) (0xb0 | chan), remembered[i], remembered_start[i]);
		}
	}
	for (uint8_t chan = 1; chan <= 9; chan++) {
		p->last_pitch_lsb[chan] = 0x00;
		p->last_pitch_msb[chan] = 0x40;
		send(p, (uint8_t) (0xe0 | chan), 0x00, 0x40);
		if (chan <= 8) {
			p->last_program[chan] = programs[chan - 1];
			send(p, (uint8_t) (0xc0 | chan), programs[chan - 1], 0);
		}
	}
}

int adl_xmi_play(const struct adl_xmi_song *song, const struct adl_gtl *bank,
	const struct adl_xmi_options *options, struct adl_stream *s, struct adl_xmi_report *report,
	char *err, size_t errlen)
{
	static const struct adl_xmi_options defaults = { 1, 0, ADL_AIL_LATER };
	struct player *p;
	uint64_t tick = 0, max_ticks, drained = 0, song_end = 0;
	int ok = 1;

	adl_stream_init(s, ADL_OPL2, "XMIDI");
	memset(report, 0, sizeof *report);
	if (options == NULL)
		options = &defaults;
	if ((p = calloc(1, sizeof *p)) == NULL)
		return fail(err, errlen, "out of memory");
	p->song = song;
	p->options = options->loops ? options : &defaults;
	p->s = s;
	p->report = report;
	for (int i = 0; i < QUEUE; i++)
		p->queue[i].channel = -1;
	for (int i = 0; i < FOR_NEST; i++)
		p->loops[i].count = -1;
	max_ticks = (uint64_t) (options->max_seconds ? options->max_seconds : 30 * 60) * ADL_AIL_RATE;

	adl_ail_opl_init(&p->driver, options->build, record, p);
	start_channels(p);
	/* the program installs the timbres the song asks for; with no list, the whole bank */
	if (song->timb) {
		for (size_t i = 0; i < song->timb_count; i++) {
			uint8_t patch = song->timb[i * 2], bank_number = song->timb[i * 2 + 1];
			const struct adl_timbre *t = adl_gtl_find(bank, bank_number, patch);

			if (t == NULL)
				report->missing_timbres++;
			else
				adl_ail_opl_install(&p->driver, bank_number, patch, t->data);
		}
	} else {
		/* the driver alone would play nothing; the program would have had to choose */
		report->whole_bank = 1;
		for (size_t i = 0; i < bank->count; i++)
			adl_ail_opl_install(&p->driver, bank->timbres[i].bank, bank->timbres[i].patch,
				bank->timbres[i].data);
	}

	while (ok && !p->out_of_memory) {
		if (p->ended) {
			if (drained == 0)
				song_end = p->now;
			/* TVFX notes end only in the driver's service; a loop's end is the stream's */
			if (s->loop_end || !adl_ail_opl_tvfx_busy(&p->driver)
					|| drained == DRAIN_SECONDS * ADL_AIL_RATE)
				break;
			adl_ail_opl_serve(&p->driver);
			drained++;
			tick++;
			p->now = tick * 1000000 / ADL_AIL_RATE;
			continue;
		}
		if (tick == max_ticks) {
			ok = fail(err, errlen, "still playing after %u seconds",
				(unsigned) (max_ticks / ADL_AIL_RATE));
			break;
		}
		/* notes due to end, then the events due, then the driver's own service */
		for (int i = 0; i < QUEUE && p->queued; i++)
			if (p->queue[i].channel >= 0 && --p->queue[i].left < 0)
				end_note(p, i);
		if (--p->interval <= 0)
			ok = play_events(p, err, errlen);
		if (p->ended)
			end_notes(p);
		adl_ail_opl_serve(&p->driver);
		tick++;
		p->now = tick * 1000000 / ADL_AIL_RATE;
	}
	if (p->out_of_memory)
		ok = fail(err, errlen, "out of memory");
	report->tvfx_notes = p->driver.tvfx_notes;
	report->dropped = p->driver.dropped;
	if (s->loop_end) {
		s->length = s->loop_end;
	} else if (drained) {
		/* the song's end, or its last TVFX write if one came later: a note that never dies
		 * away (one left without a voice) adds no silence */
		uint64_t last = s->count ? s->writes[s->count - 1].time : 0;

		s->length = last > song_end ? last : song_end;
	} else if (p->now > s->length) {
		s->length = p->now;
	}
	free(p);
	return ok;
}
