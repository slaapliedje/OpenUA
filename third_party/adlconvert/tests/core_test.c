/* Builds small files in each supported format, imports them and checks the writes and their
 * times; then renders a programmed tone and checks its pitch. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "import.h"
#include "render.h"

static int failures;

#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		failures++; \
	} \
} while (0)

static void expect(const struct adl_stream *s, size_t i, uint64_t time, uint16_t reg, uint8_t value)
{
	CHECK(i < s->count);
	if (i >= s->count)
		return;
	if (s->writes[i].time != time || s->writes[i].reg != reg || s->writes[i].value != value) {
		printf("write %zu: got %llu us %03x=%02x, want %llu us %03x=%02x\n", i,
			(unsigned long long) s->writes[i].time, s->writes[i].reg, s->writes[i].value,
			(unsigned long long) time, reg, value);
		failures++;
	}
}

static size_t header_v1(uint8_t *f, uint32_t data_bytes, uint8_t hw, int four_byte_hw)
{
	memcpy(f, "DBRAWOPL", 8);
	f[8] = 0, f[9] = 0, f[10] = 1, f[11] = 0;
	memset(f + 12, 0, 12);
	f[16] = (uint8_t) data_bytes;
	f[20] = hw;
	return four_byte_hw ? 24 : 21;
}

static void test_dro_v1(int four_byte_hw)
{
	uint8_t f[64];
	/* reg 20=01, wait 3 ms, escaped reg 01=20, wait 0x0102+1 ms, high chip, reg b0=31 */
	static const uint8_t data[] = { 0x20, 0x01, 0x00, 0x02, 0x04, 0x01, 0x20, 0x01, 0x02, 0x01,
		0x03, 0xb0, 0x31 };
	size_t at = header_v1(f, sizeof data, 2, four_byte_hw);
	struct adl_stream s;
	char err[128];

	memcpy(f + at, data, sizeof data);
	CHECK(adl_import_dro(f, at + sizeof data, &s, err, sizeof err));
	CHECK(s.chip == ADL_DUAL_OPL2);
	CHECK(s.count == 3);
	expect(&s, 0, 0, 0x020, 0x01);
	expect(&s, 1, 3000, 0x001, 0x20);
	expect(&s, 2, 3000 + 259000, 0x1b0, 0x31);
	adl_stream_free(&s);
}

static void test_dro_v2(void)
{
	uint8_t f[64] = "DBRAWOPL";
	/* codemap: 0 -> 20h, 1 -> b0h; short delay code 2, long delay code 3 */
	static const uint8_t pairs[] = { 0x00, 0x21, 0x02, 0x09, 0x81, 0x2a, 0x03, 0x01, 0x01, 0x00 };
	struct adl_stream s;
	char err[128];

	f[8] = 2, f[9] = 0, f[10] = 0, f[11] = 0;
	f[12] = sizeof pairs / 2;
	f[20] = 2;                       /* OPL3 */
	f[23] = 2, f[24] = 3, f[25] = 2;
	f[26] = 0x20, f[27] = 0xb0;
	memcpy(f + 28, pairs, sizeof pairs);
	CHECK(adl_import_dro(f, 28 + sizeof pairs, &s, err, sizeof err));
	CHECK(s.chip == ADL_OPL3);
	CHECK(s.count == 3);
	expect(&s, 0, 0, 0x020, 0x21);
	expect(&s, 1, 10000, 0x1b0, 0x2a);
	expect(&s, 2, 10000 + 512000, 0x0b0, 0x00);
	adl_stream_free(&s);
}

static void test_imf(void)
{
	/* type 0: a zero record, then 20=01 waiting 7 ticks, b0=20 waiting 0 */
	static const uint8_t type0[] = { 0, 0, 0, 0, 0x20, 0x01, 7, 0, 0xb0, 0x20, 0, 0 };
	/* type 1: 8 bytes of records then a tag */
	static const uint8_t type1[] = { 8, 0, 0x20, 0x01, 0x30, 0x02, 0xb0, 0x20, 0, 0, 'h', 'i' };
	struct adl_stream s;
	char err[128];

	CHECK(adl_import_imf(type0, sizeof type0, 700, &s, err, sizeof err));
	CHECK(strcmp(s.format, "IMF type 0") == 0);
	CHECK(s.count == 2);
	expect(&s, 0, 0, 0x20, 0x01);
	expect(&s, 1, 10000, 0xb0, 0x20);     /* 7 ticks at 700 Hz */
	adl_stream_free(&s);

	CHECK(adl_import_imf(type1, sizeof type1, 560, &s, err, sizeof err));
	CHECK(strcmp(s.format, "IMF type 1") == 0);
	CHECK(s.count == 2);
	expect(&s, 1, 1000000, 0xb0, 0x20);  /* 560 ticks at 560 Hz */
	adl_stream_free(&s);
}

static void test_rejects(void)
{
	uint8_t f[64];
	struct adl_stream s;
	char err[128];
	size_t at = header_v1(f, 40, 0, 1);

	CHECK(!adl_import_dro(f, at, &s, err, sizeof err));  /* data past the end */
	adl_stream_free(&s);
	CHECK(!adl_import_dro((const uint8_t *) "DBRAWOPX", 8, &s, err, sizeof err));
	adl_stream_free(&s);
}

/* Channel 0 as one sine operator at 440 Hz: F-number 580, block 4. */
static void test_render_tone(void)
{
	static const uint8_t regs[][2] = {
		{ 0x20, 0x21 }, { 0x40, 0x3f },                  /* modulator silent */
		{ 0x23, 0x21 }, { 0x43, 0x00 }, { 0x63, 0xf0 }, { 0x83, 0x00 },
		{ 0xc0, 0x01 },                                  /* operators added */
		{ 0xa0, 0x44 }, { 0xb0, 0x32 },                  /* key on */
	};
	struct adl_stream s;
	struct adl_pcm pcm;
	size_t crossings = 0, from;

	adl_stream_init(&s, ADL_OPL2, "test");
	for (size_t i = 0; i < sizeof regs / sizeof regs[0]; i++)
		adl_stream_add(&s, 0, regs[i][0], regs[i][1]);
	s.length = 1000000;
	CHECK(adl_render(&s, 49716, 0, &pcm));
	CHECK(pcm.frames == 49716);
	from = pcm.frames / 2;
	for (size_t i = from + 1; i < pcm.frames; i++)
		if (pcm.samples[(i - 1) * 2] < 0 && pcm.samples[i * 2] >= 0)
			crossings++;
	/* half a second of 440 Hz */
	if (crossings < 218 || crossings > 222) {
		printf("tone: %zu rising crossings in 0.5 s, want 220\n", crossings);
		failures++;
	}
	/* OPL2 mode plays the same on both sides, one a sample behind the other as on the real
	 * chip (Nuked's "output one sample later" quirk): here the right */
	for (size_t i = from; i < from + 100; i++)
		CHECK(pcm.samples[i * 2 + 1] == pcm.samples[(i - 1) * 2]);
	adl_pcm_free(&pcm);
	adl_stream_free(&s);
}

int main(void)
{
	test_dro_v1(1);
	test_dro_v1(0);
	test_dro_v2();
	test_imf();
	test_rejects();
	test_render_tone();
	printf("%s\n", failures ? "FAILED" : "ok");
	return failures != 0;
}
