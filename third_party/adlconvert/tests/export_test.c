/* Exports a programmed tone and checks the pitch after resampling, the word-aligned lengths and
 * loop points, the gain, and the headers of each file format. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "export.h"

static int failures;

#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		failures++; \
	} \
} while (0)

/* Channel 0 as one sine operator at 440 Hz, from 0 for length microseconds. */
static void tone(struct adl_stream *s, uint64_t length)
{
	static const uint8_t regs[][2] = {
		{ 0x20, 0x21 }, { 0x40, 0x3f },
		{ 0x23, 0x21 }, { 0x43, 0x00 }, { 0x63, 0xf0 }, { 0x83, 0x00 },
		{ 0xc0, 0x01 }, { 0xa0, 0x44 }, { 0xb0, 0x32 },
	};

	adl_stream_init(s, ADL_OPL2, "test");
	for (size_t i = 0; i < sizeof regs / sizeof regs[0]; i++)
		adl_stream_add(s, 0, regs[i][0], regs[i][1]);
	adl_stream_add(s, length, 0xb0, 0x12);
	s->length = length;
}

static size_t rising(const struct adl_export *e, size_t from, size_t to)
{
	size_t n = 0;

	for (size_t i = from + 1; i < to; i++)
		if (e->samples[(i - 1) * e->channels] < 0 && e->samples[i * e->channels] >= 0)
			n++;
	return n;
}

static uint8_t *slurp(const char *path, size_t *size)
{
	FILE *f = fopen(path, "rb");
	uint8_t *d = malloc(1 << 20);

	*size = fread(d, 1, 1 << 20, f);
	fclose(f);
	return d;
}

static uint32_t be32(const uint8_t *p)
{
	return (uint32_t) p[0] << 24 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 8 | p[3];
}

static void test_tone(void)
{
	struct adl_stream s;
	struct adl_export e;
	struct adl_export_options o = { 12517, 1, 8, 0, 1, 0, 0, 0, 0, 0 };
	char err[128];
	int16_t peak = 0;
	size_t n;

	tone(&s, 1000000);
	CHECK(adl_export(&s, &o, &e, err, sizeof err));
	CHECK(e.rate == 12517);
	CHECK(e.frames % 2 == 0);
	/* a second of tone, the release, and nothing after it */
	CHECK(e.frames >= 12517 && e.frames < 12517 * 2);
	CHECK(e.loop_end == 0);
	n = rising(&e, 12517 / 4, 12517 * 3 / 4);
	if (n < 218 || n > 222) {
		printf("tone: %zu rising crossings in 0.5 s, want 220\n", n);
		failures++;
	}
	for (size_t i = 0; i < e.frames; i++)
		if (abs(e.samples[i]) > peak)
			peak = (int16_t) abs(e.samples[i]);
	/* normalised to 98% of full scale */
	CHECK(peak >= 122 && peak <= 125);
	CHECK(e.clipped == 0);
	adl_export_free(&e);

	/* 16-bit stereo at a fixed gain: the chip's own level, two equal channels */
	o.channels = 2;
	o.bits = 16;
	o.normalize = 0;
	o.rate = 24585;
	CHECK(adl_export(&s, &o, &e, err, sizeof err));
	CHECK(e.gain_db == 0);
	CHECK(e.samples[20000] == e.samples[20001] || abs(e.samples[20000] - e.samples[20001]) < 600);
	adl_export_free(&e);
	adl_stream_free(&s);
}

static void test_loop_and_files(void)
{
	struct adl_stream s;
	struct adl_export e;
	struct adl_export_options o = { 16574, 1, 8, 0, 1, 0, 0, 0, 0, 0 };
	char err[128];
	uint8_t *d;
	size_t size;

	tone(&s, 2000000);
	/* a loop that does not fall on whole or even samples */
	o.loop_start = 333333;
	o.loop_end = 1777777;
	CHECK(adl_export(&s, &o, &e, err, sizeof err));
	CHECK(e.loop_start % 2 == 0 && e.loop_end % 2 == 0);
	CHECK(e.loop_end == e.frames);
	CHECK(e.loop_start == 5524);                /* 0.333333 s at 16574 Hz, to even */
	CHECK(e.loop_end - e.loop_start == 23940);  /* 1.444444 s */

	CHECK(adl_export_write("export_test.8svx", &e, ADL_FORMAT_8SVX, err, sizeof err));
	d = slurp("export_test.8svx", &size);
	CHECK(memcmp(d, "FORM", 4) == 0 && memcmp(d + 8, "8SVXVHDR", 8) == 0);
	CHECK(be32(d + 4) == size - 8);
	CHECK(be32(d + 20) == e.loop_start);
	CHECK(be32(d + 24) == e.loop_end - e.loop_start);
	CHECK((d[32] << 8 | d[33]) == 16574);
	CHECK(memcmp(d + 40, "BODY", 4) == 0 && be32(d + 44) == e.frames);
	CHECK((int8_t) d[48 + 1000] == e.samples[1000]);
	free(d);

	CHECK(adl_export_write("export_test.pcm", &e, ADL_FORMAT_U6PC, err, sizeof err));
	d = slurp("export_test.pcm", &size);
	CHECK(memcmp(d, "U6PC", 4) == 0 && be32(d + 4) == 16574 && be32(d + 8) == e.frames);
	CHECK(be32(d + 12) == e.loop_start && size == 16 + e.frames);
	free(d);

	CHECK(adl_export_write("export_test.adpc", &e, ADL_FORMAT_ADPC, err, sizeof err));
	d = slurp("export_test.adpc", &size);
	CHECK(memcmp(d, "ADPC", 4) == 0 && be32(d + 12) == 16574 && be32(d + 16) == e.frames);
	CHECK(be32(d + 20) == e.loop_start && be32(d + 24) == e.loop_end && be32(d + 28) == 32);
	CHECK(size == 32 + e.frames);
	free(d);

	CHECK(adl_export_write("export_test.wav", &e, ADL_FORMAT_WAV, err, sizeof err));
	d = slurp("export_test.wav", &size);
	CHECK(memcmp(d, "RIFF", 4) == 0 && memcmp(d + 8, "WAVEfmt ", 8) == 0);
	CHECK(memcmp(d + 36, "smpl", 4) == 0 && memcmp(d + 104, "data", 4) == 0);
	CHECK(d[112 + 1000] == (uint8_t) (e.samples[1000] + 128));
	free(d);
	remove("export_test.8svx");
	remove("export_test.pcm");
	remove("export_test.adpc");
	remove("export_test.wav");

	e.channels = 2;
	CHECK(!adl_export_write("export_test.8svx", &e, ADL_FORMAT_8SVX, err, sizeof err));
	e.channels = 1;
	adl_export_free(&e);
	adl_stream_free(&s);
}

int main(void)
{
	test_tone();
	test_loop_and_files();
	printf("%s\n", failures ? "FAILED" : "ok");
	return failures != 0;
}
