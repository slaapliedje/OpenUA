/* Builds a small XMIDI file and timbre bank and checks what the AIL driver writes for them:
 * the timbre's registers, the pitch of a note, its length, the drum kit and loop points, and
 * a TVFX effect and instrument in both builds of the driver, and a channel lock. */
#include <stdio.h>
#include <string.h>

#include "gtl.h"
#include "xmidi.h"

static int failures;

#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		failures++; \
	} \
} while (0)

static size_t put_chunk(uint8_t *at, const char *id, const uint8_t *data, size_t size)
{
	memcpy(at, id, 4);
	at[4] = (uint8_t) (size >> 24), at[5] = (uint8_t) (size >> 16);
	at[6] = (uint8_t) (size >> 8), at[7] = (uint8_t) size;
	memcpy(at + 8, data, size);
	return 8 + size;
}

/* FORM XDIR { INFO } CAT XMID { FORM XMID { TIMB EVNT } } */
static size_t build_xmi(uint8_t *out, const uint8_t *timb, size_t timb_size,
	const uint8_t *events, size_t events_size)
{
	uint8_t form[512], body[512], cat[600];
	static const uint8_t info[] = { 1, 0 };
	size_t n = 0, f = 0, c = 0;

	memcpy(body, "XDIR", 4);
	n = 4 + put_chunk(body + 4, "INFO", info, sizeof info);
	n = put_chunk(out, "FORM", body, n);

	memcpy(form, "XMID", 4);
	f = 4;
	f += put_chunk(form + f, "TIMB", timb, timb_size);
	f += put_chunk(form + f, "EVNT", events, events_size);
	memcpy(cat, "XMID", 4);
	c = 4 + put_chunk(cat + 4, "FORM", form, f);
	return n + put_chunk(out + n, "CAT ", cat, c);
}

/* Two timbres: patch 0 of bank 0, a sine carrier, and drum 36, which sounds at note 48. */
static size_t build_bank(uint8_t *out)
{
	static const uint8_t timbre[14] = {
		14, 0, 0,                        /* size, transpose */
		0x01, 0x3f, 0xf0, 0x0f, 0x00,    /* modulator 20 40 60 80 E0 */
		0x01,                            /* C0: additive */
		0x21, 0x00, 0xf0, 0x0f, 0x00,    /* carrier 20 40 60 80 E0 */
	};
	size_t at = 0;

	memcpy(out, (const uint8_t[]) { 0, 0, 14, 0, 0, 0, 36, 127, 28, 0, 0, 0, 0xff, 0xff }, 14);
	at = 14;
	memcpy(out + at, timbre, 14);
	memcpy(out + at + 14, timbre, 14);
	out[at + 14 + 2] = 48;
	return at + 28;
}

static int find(const struct adl_stream *s, size_t from, uint16_t reg, uint8_t value)
{
	for (size_t i = from; i < s->count; i++)
		if (s->writes[i].reg == reg && s->writes[i].value == value)
			return (int) i;
	return -1;
}

static void test_bank(void)
{
	uint8_t data[64];
	struct adl_gtl gtl;
	char err[128];
	size_t size = build_bank(data);

	CHECK(adl_gtl_parse(data, size, &gtl, err, sizeof err));
	CHECK(gtl.count == 2);
	CHECK(adl_gtl_find(&gtl, 0, 0) != NULL);
	CHECK(adl_gtl_find(&gtl, 127, 36) && adl_gtl_find(&gtl, 127, 36)->data[2] == 48);
	CHECK(adl_gtl_find(&gtl, 0, 1) == NULL);
	adl_gtl_free(&gtl);
	CHECK(!adl_gtl_parse(data, 10, &gtl, err, sizeof err));
	adl_gtl_free(&gtl);
}

static void test_note(void)
{
	static const uint8_t timb[] = { 2, 0, 0, 0, 36, 127 };
	/* program 0 on channel 2, middle C for 120 intervals, a drum, then the end */
	static const uint8_t events[] = {
		0xc1, 0x00,
		0x91, 60, 127, 0x78,
		0x7f, 0x7f, 0x02,                /* 256 intervals */
		0x99, 36, 100, 0x0a,
		0x7f,
		0xff, 0x2f, 0x00,
	};
	uint8_t file[1024], bankdata[64];
	struct adl_xmi xmi;
	struct adl_gtl gtl;
	struct adl_stream s;
	struct adl_xmi_report report;
	char err[128];
	size_t size = build_xmi(file, timb, sizeof timb, events, sizeof events);
	int on, off, drum;

	CHECK(adl_xmi_parse(file, size, &xmi, err, sizeof err));
	CHECK(xmi.count == 1);
	CHECK(xmi.songs[0].timb_count == 2);
	CHECK(adl_gtl_parse(bankdata, build_bank(bankdata), &gtl, err, sizeof err));
	CHECK(adl_xmi_play(&xmi.songs[0], &gtl, NULL, &s, &report, err, sizeof err));
	CHECK(report.notes == 2);
	CHECK(report.missing_timbres == 0);

	/* the first free voice is voice 0: carrier level at full volume, then C4, which the
	 * driver plays as F-number 2B2h in block 3 */
	CHECK(find(&s, 0, 0x23, 0x21) >= 0);
	CHECK(find(&s, 0, 0x43, 0x00) >= 0);
	CHECK(find(&s, 0, 0xa0, 0xb2) >= 0);
	on = find(&s, 0, 0xb0, 0x2e);
	CHECK(on >= 0);
	if (on >= 0)
		CHECK(s.writes[on].time == 0);
	/* a note of 120 intervals keys off a second later */
	off = find(&s, (size_t) on + 1, 0xb0, 0x0e);
	CHECK(off >= 0);
	if (off >= 0)
		CHECK(s.writes[off].time == 1000000);
	/* the drum sounds at its timbre's note, C3 (block 2), on the next voice, 256 intervals in */
	drum = find(&s, 0, 0xb1, 0x2a);
	CHECK(drum >= 0);
	if (drum >= 0)
		CHECK(s.writes[drum].time == 256 * 1000000 / 120);
	CHECK(s.loop_end == 0);
	adl_stream_free(&s);
	adl_xmi_free(&xmi);
	adl_gtl_free(&gtl);
}

static void test_loops(void)
{
	static const uint8_t timb[] = { 1, 0, 0, 0 };
	/* a FOR twice around a note, inside a FOR for ever */
	static const uint8_t events[] = {
		0xc1, 0x00,
		0xb1, 116, 0,
		0x1e,                            /* 30 intervals */
		0xb1, 116, 2,
		0x91, 60, 127, 0x0f,
		0x0f,
		0xb1, 117, 127,
		0xb1, 117, 127,
		0xff, 0x2f, 0x00,
	};
	uint8_t file[1024], bankdata[64];
	struct adl_xmi xmi;
	struct adl_gtl gtl;
	struct adl_stream s;
	struct adl_xmi_report report;
	struct adl_xmi_options options = { 3, 0, ADL_AIL_LATER };
	char err[128];
	size_t size = build_xmi(file, timb, sizeof timb, events, sizeof events);

	CHECK(adl_xmi_parse(file, size, &xmi, err, sizeof err));
	CHECK(adl_gtl_parse(bankdata, build_bank(bankdata), &gtl, err, sizeof err));
	CHECK(adl_xmi_play(&xmi.songs[0], &gtl, &options, &s, &report, err, sizeof err));
	/* each time round: 30 intervals, then the note twice at 15 each: 60 intervals */
	CHECK(report.looped);
	CHECK(report.notes == 6);
	CHECK(s.loop_start == 120 * 1000000 / 120);
	CHECK(s.loop_end == 180 * 1000000 / 120);
	CHECK(s.length == s.loop_end);
	adl_stream_free(&s);
	adl_xmi_free(&xmi);
	adl_gtl_free(&gtl);
}

/* A bank with one TVFX timbre, bank 0 patch 0, without envelopes: type 2 (an effect) or 1 (an
 * instrument). Its frequency ramps up four F-numbers after key-on; both levels start at full
 * and in the key-off phase fall by two chip steps a refresh, through zero. */
static size_t build_tvfx_bank(uint8_t *out, uint8_t type)
{
	enum { HOLD = 0x36, RAMP = 0x3a, DECAY = 0x42, SIZE = 0x4a };
	static const uint16_t params[8][3] = {
		{ 0x2000, RAMP, HOLD },      /* frequency: F-number 80h */
		{ 0xfc00, HOLD, DECAY },     /* modulator level 63 */
		{ 0xfc00, HOLD, DECAY },     /* carrier level 63 */
		{ 100, HOLD, HOLD },         /* priority */
		{ 0, HOLD, HOLD },           /* feedback */
		{ 0x1000, HOLD, HOLD },      /* MULT 1 */
		{ 0x1000, HOLD, HOLD },
		{ 0, HOLD, HOLD },           /* wave selects */
	};
	/* a jump by nothing, which holds; 4 refreshes of +1 F-number; 100 of -2 levels */
	static const uint8_t lists[] = {
		0x00, 0x00, 0x00, 0x00,
		0x04, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x64, 0x00, 0x00, 0xf8, 0x00, 0x00, 0x00, 0x00,
	};
	uint8_t *t = out + 8;

	memcpy(out, (const uint8_t[]) { 0, 0, 8, 0, 0, 0, 0xff, 0xff }, 8);
	memset(t, 0, SIZE);
	t[0] = SIZE;
	t[3] = type;
	t[4] = 9;                        /* an effect's key-on phase: 10 refreshes */
	for (int i = 0; i < 8; i++)
		for (int j = 0; j < 3; j++) {
			/* list offsets count from the byte after the size word */
			uint16_t v = (uint16_t) (j == 0 ? params[i][j] : params[i][j] - 2);

			t[6 + i * 6 + j * 2] = (uint8_t) v;
			t[7 + i * 6 + j * 2] = (uint8_t) (v >> 8);
		}
	memcpy(t + HOLD, lists, sizeof lists);
	return 8 + SIZE;
}

static uint64_t tick_time(unsigned tick)
{
	return (uint64_t) tick * 1000000 / 120;
}

static uint64_t tick_of(uint64_t time)
{
	return (time * 120 + 999999) / 1000000;
}

static int play_tvfx(uint8_t type, const uint8_t *events, size_t events_size,
	enum adl_ail_build build, struct adl_stream *s, struct adl_xmi_report *report)
{
	static const uint8_t timb[] = { 1, 0, 0, 0 };
	struct adl_xmi_options options = { 1, 0, build };
	uint8_t file[1024], bankdata[128];
	struct adl_xmi xmi;
	struct adl_gtl gtl;
	char err[128];
	int ok;

	ok = adl_xmi_parse(file, build_xmi(file, timb, sizeof timb, events, events_size), &xmi, err, sizeof err);
	ok = ok && adl_gtl_parse(bankdata, build_tvfx_bank(bankdata, type), &gtl, err, sizeof err);
	ok = ok && adl_xmi_play(&xmi.songs[0], &gtl, &options, s, report, err, sizeof err);
	adl_xmi_free(&xmi);
	adl_gtl_free(&gtl);
	return ok;
}

/* The last write to a register, or -1. */
static int last_write(const struct adl_stream *s, uint16_t reg)
{
	for (size_t i = s->count; i-- > 0; )
		if (s->writes[i].reg == reg)
			return (int) i;
	return -1;
}

static void test_tvfx_effect(void)
{
	/* the effect on channel 2 for 1000 intervals, the song ending 127 intervals in */
	static const uint8_t events[] = {
		0xc1, 0x00,
		0x91, 60, 127, 0x87, 0x68,
		0x7f,
		0xff, 0x2f, 0x00,
	};
	struct adl_stream s, old;
	struct adl_xmi_report report;
	uint64_t last_level = 0;
	int i, gaps_ok = 1, levels = 0;
	uint8_t shadow[256];

	CHECK(play_tvfx(2, events, sizeof events, ADL_AIL_LATER, &s, &report));
	CHECK(report.notes == 1);
	CHECK(report.tvfx_notes == 1);
	/* voice 0, keyed on in block 2 at F-number 80h, both operators at full level */
	CHECK(find(&s, 0, 0xa0, 0x80) >= 0);
	i = find(&s, 0, 0xb0, 0x28);
	CHECK(i >= 0 && s.writes[i].time == 0);
	CHECK(find(&s, 0, 0x43, 0x00) >= 0);
	CHECK(find(&s, 0, 0x23, 0x21) >= 0);
	/* refreshes come every other service; the ramp starts on the second and ends on the fifth */
	i = find(&s, 0, 0xa0, 0x81);
	CHECK(i >= 0 && s.writes[i].time == tick_time(3));
	i = find(&s, 0, 0xa0, 0x84);
	CHECK(i >= 0 && s.writes[i].time == tick_time(9));
	CHECK(find(&s, 0, 0xa0, 0x85) < 0);
	/* the key-on phase ends after 10 refreshes by itself; the levels fall from the 12th and
	 * go to the chip on every other refresh, until they pass zero on the 43rd (tick 85) and
	 * the voice keys off, well after the song's end */
	for (size_t w = 0; w < s.count; w++) {
		if (s.writes[w].reg != 0x43 || s.writes[w].time <= tick_time(23))
			continue;
		if (levels++ && tick_of(s.writes[w].time) - last_level != 4)
			gaps_ok = 0;
		last_level = tick_of(s.writes[w].time);
	}
	CHECK(gaps_ok);
	CHECK(levels == 16);
	i = last_write(&s, 0x43);
	CHECK(i >= 0 && s.writes[i].value == 0x3f && s.writes[i].time == tick_time(85));
	i = last_write(&s, 0xb0);
	CHECK(i >= 0 && s.writes[i].value == 0x08 && s.writes[i].time == tick_time(85));
	CHECK(s.length == tick_time(128));

	/* the 1991 build writes the same notes without writes that leave a register as it was */
	CHECK(play_tvfx(2, events, sizeof events, ADL_AIL_1991, &old, &report));
	CHECK(old.count < s.count);
	memset(shadow, 0, sizeof shadow);
	gaps_ok = 1;
	for (size_t w = 0; w < old.count; w++) {
		uint8_t reg = (uint8_t) old.writes[w].reg;

		if (w >= 245 && shadow[reg] == old.writes[w].value)
			gaps_ok = 0;
		shadow[reg] = old.writes[w].value;
	}
	CHECK(gaps_ok);
	i = last_write(&old, 0xb0);
	CHECK(i >= 0 && old.writes[i].value == 0x08 && old.writes[i].time == tick_time(85));
	adl_stream_free(&s);
	adl_stream_free(&old);
}

static void test_tvfx_instrument(void)
{
	/* middle C on channel 2 for 30 intervals; the song ends 40 intervals in */
	static const uint8_t events[] = {
		0xc1, 0x00,
		0x91, 60, 127, 0x1e,
		0x28,
		0xff, 0x2f, 0x00,
	};
	struct adl_stream s;
	struct adl_xmi_report report;
	int i;

	CHECK(play_tvfx(1, events, sizeof events, ADL_AIL_LATER, &s, &report));
	CHECK(report.tvfx_notes == 1);
	/* an instrument plays the note's pitch, as a 14-byte timbre does: 2B2h in block 3 */
	CHECK(find(&s, 0, 0xa0, 0xb2) >= 0);
	i = find(&s, 0, 0xb0, 0x2e);
	CHECK(i >= 0 && s.writes[i].time == 0);
	CHECK(find(&s, 0, 0xa0, 0x80) < 0);
	/* the note-off at tick 30 starts the key-off phase at the next refresh (tick 31): the key
	 * stays down while the levels fall, and comes up when they are gone, at tick 97 */
	i = find(&s, 0, 0xb0, 0x0e);
	CHECK(i >= 0 && s.writes[i].time == tick_time(97));
	CHECK(last_write(&s, 0xb0) == i);
	CHECK(s.length == tick_time(97));
	adl_stream_free(&s);
}

static void test_channel_lock(void)
{
	static const uint8_t timb[] = { 1, 0, 0, 0 };
	/* channel 3 locks a channel (the driver's channel 9, the highest with fewest notes), sets
	 * patch 0 there and plays on it; channel 9's own note is dropped while it is locked */
	static const uint8_t events[] = {
		0xb2, 110, 127,
		0xc2, 0x00,
		0x92, 60, 127, 0x0a,
		0x98, 62, 127, 0x0a,
		0x14,
		0xb2, 110, 0,
		0xff, 0x2f, 0x00,
	};
	uint8_t file[1024], bankdata[64];
	struct adl_xmi xmi;
	struct adl_gtl gtl;
	struct adl_stream s;
	struct adl_xmi_report report;
	char err[128];

	CHECK(adl_xmi_parse(file, build_xmi(file, timb, sizeof timb, events, sizeof events), &xmi, err, sizeof err));
	CHECK(adl_gtl_parse(bankdata, build_bank(bankdata), &gtl, err, sizeof err));
	CHECK(adl_xmi_play(&xmi.songs[0], &gtl, NULL, &s, &report, err, sizeof err));
	CHECK(report.notes == 1);
	CHECK(find(&s, 0, 0xb0, 0x2e) >= 0);
	CHECK(find(&s, 0, 0xb1, 0x2e) < 0 && find(&s, 0, 0xb0, 0x2f) < 0);
	adl_stream_free(&s);
	adl_xmi_free(&xmi);
	adl_gtl_free(&gtl);
}

static void test_rejects(void)
{
	struct adl_xmi xmi;
	char err[128];

	CHECK(!adl_xmi_parse((const uint8_t *) "FORM\0\0\0\4XDIR", 12, &xmi, err, sizeof err));
	adl_xmi_free(&xmi);
	CHECK(!adl_xmi_parse((const uint8_t *) "MThd\0\0\0\6\0\0\0\1", 12, &xmi, err, sizeof err));
	adl_xmi_free(&xmi);
}

int main(void)
{
	test_bank();
	test_note();
	test_loops();
	test_tvfx_effect();
	test_tvfx_instrument();
	test_channel_lock();
	test_rejects();
	printf("%s\n", failures ? "FAILED" : "ok");
	return failures != 0;
}
