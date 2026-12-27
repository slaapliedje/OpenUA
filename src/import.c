#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "import.h"

static uint16_t le16(const uint8_t *p)
{
	return (uint16_t) (p[0] | p[1] << 8);
}

static uint32_t le32(const uint8_t *p)
{
	return (uint32_t) p[0] | (uint32_t) p[1] << 8 | (uint32_t) p[2] << 16 | (uint32_t) p[3] << 24;
}

static int fail(char *err, size_t errlen, const char *format, ...)
{
	va_list args;

	va_start(args, format);
	vsnprintf(err, errlen, format, args);
	va_end(args);
	return 0;
}

static int out_of_memory(char *err, size_t errlen)
{
	return fail(err, errlen, "out of memory");
}

/* DOSBox's raw OPL capture. Version 0.1 (DOSBox 0.61-0.72) is a byte code: 00 and 01 delay
 * by a byte or a word plus one millisecond, 02 and 03 select the low or high chip or bank,
 * 04 escapes a register below 05, and anything else is a register then its value. Version 2.0
 * (0.73 on) is pairs of a register index into a table and a value, two of the indexes standing
 * for short and long delays; bit 7 of the index selects the high bank. */
static int import_dro_v1(const uint8_t *data, size_t size, struct adl_stream *s, char *err, size_t errlen)
{
	static const enum adl_chip chips[] = { ADL_OPL2, ADL_OPL3, ADL_DUAL_OPL2 };
	uint32_t length;
	size_t at, end;
	uint64_t now = 0;
	uint16_t bank = 0;

	if (size < 24)
		return fail(err, errlen, "DRO 0.1 header is cut short");
	length = le32(data + 16);
	if (data[20] > 2)
		return fail(err, errlen, "DRO 0.1 names hardware type %u", data[20]);
	adl_stream_init(s, chips[data[20]], "DRO 0.1");
	/* Early 0.1 files gave the hardware type one byte, later ones four, with no change of
	 * version: the padding of the four-byte kind is zero. */
	at = data[21] || data[22] || data[23] ? 21 : 24;
	end = at + length;
	if (end > size)
		return fail(err, errlen, "DRO 0.1 data runs %zu bytes past the end of the file", end - size);
	while (at < end) {
		uint8_t code = data[at++];

		switch (code) {
		case 0x00:
			if (at + 1 > end)
				return fail(err, errlen, "DRO 0.1 delay cut short at byte %zu", at);
			now += (uint64_t) (data[at] + 1) * 1000;
			at++;
			break;
		case 0x01:
			if (at + 2 > end)
				return fail(err, errlen, "DRO 0.1 delay cut short at byte %zu", at);
			now += (uint64_t) (le16(data + at) + 1) * 1000;
			at += 2;
			break;
		case 0x02:
		case 0x03:
			bank = code == 0x03 ? 0x100 : 0;
			break;
		case 0x04:
			if (at + 1 > end)
				return fail(err, errlen, "DRO 0.1 escape cut short at byte %zu", at);
			code = data[at++];
			/* the escaped byte is a register */
			/* fall through */
		default:
			if (at + 1 > end)
				return fail(err, errlen, "DRO 0.1 write cut short at byte %zu", at);
			if (!adl_stream_add(s, now, bank | code, data[at]))
				return out_of_memory(err, errlen);
			at++;
			break;
		}
	}
	if (now > s->length)
		s->length = now;
	return 1;
}

static int import_dro_v2(const uint8_t *data, size_t size, struct adl_stream *s, char *err, size_t errlen)
{
	static const enum adl_chip chips[] = { ADL_OPL2, ADL_DUAL_OPL2, ADL_OPL3 };
	uint32_t pairs;
	uint8_t short_delay, long_delay, mapped;
	const uint8_t *codemap;
	size_t at;
	uint64_t now = 0;

	if (size < 26)
		return fail(err, errlen, "DRO 2.0 header is cut short");
	pairs = le32(data + 12);
	if (data[20] > 2)
		return fail(err, errlen, "DRO 2.0 names hardware type %u", data[20]);
	if (data[21] != 0 || data[22] != 0)
		return fail(err, errlen, "DRO 2.0 format %u, compression %u: only 0, 0 exists", data[21], data[22]);
	adl_stream_init(s, chips[data[20]], "DRO 2.0");
	short_delay = data[23];
	long_delay = data[24];
	mapped = data[25];
	codemap = data + 26;
	at = 26 + (size_t) mapped;
	if (mapped > 128 || at + (size_t) pairs * 2 > size)
		return fail(err, errlen, "DRO 2.0 holds fewer pairs than its header says");
	for (uint32_t i = 0; i < pairs; i++, at += 2) {
		uint8_t index = data[at], value = data[at + 1];

		if (index == short_delay)
			now += (uint64_t) (value + 1) * 1000;
		else if (index == long_delay)
			now += (uint64_t) (value + 1) * 256 * 1000;
		else if ((index & 0x7f) >= mapped)
			return fail(err, errlen, "DRO 2.0 pair %u uses register index %u of %u", i, index & 0x7f, mapped);
		else if (!adl_stream_add(s, now, (uint16_t) ((index & 0x80) << 1 | codemap[index & 0x7f]), value))
			return out_of_memory(err, errlen);
	}
	if (now > s->length)
		s->length = now;
	return 1;
}

int adl_import_dro(const uint8_t *data, size_t size, struct adl_stream *s, char *err, size_t errlen)
{
	adl_stream_init(s, ADL_OPL2, "DRO");
	if (size < 12 || memcmp(data, "DBRAWOPL", 8) != 0)
		return fail(err, errlen, "not a DRO file");
	if (le16(data + 8) == 0 && le16(data + 10) == 1)
		return import_dro_v1(data, size, s, err, errlen);
	if (le16(data + 8) == 2 && le16(data + 10) == 0)
		return import_dro_v2(data, size, s, err, errlen);
	return fail(err, errlen, "DRO version %u.%u is unknown", le16(data + 8), le16(data + 10));
}

/* id Software's music format: records of register, value and a 16-bit delay in ticks after
 * the write. Type 0 is records alone; type 1 starts with the length of the records in bytes
 * and may end with a tag. The tick rate is not in the file: 560 Hz in Commander Keen and
 * most others, 700 Hz in Wolfenstein 3-D, Spear of Destiny and Blake Stone (.WLF). */
int adl_import_imf(const uint8_t *data, size_t size, uint32_t rate, struct adl_stream *s,
	char *err, size_t errlen)
{
	size_t at = 0, end = size;
	uint64_t ticks = 0;
	uint16_t first;

	adl_stream_init(s, ADL_OPL2, "IMF");
	if (rate == 0)
		return fail(err, errlen, "IMF needs a tick rate");
	if (size < 4)
		return fail(err, errlen, "IMF file holds no records");
	first = le16(data);
	if (first != 0 && first % 4 == 0 && (size_t) first + 2 <= size) {
		strcpy(s->format, "IMF type 1");
		at = 2;
		end = 2 + (size_t) first;
	} else {
		strcpy(s->format, "IMF type 0");
		end = size - size % 4;
	}
	for (; at + 4 <= end; at += 4) {
		uint64_t now = (ticks * 1000000 + rate / 2) / rate;

		/* register 0 holds nothing: type 0 files pad their start with zero records */
		if (data[at] != 0 && !adl_stream_add(s, now, data[at], data[at + 1]))
			return out_of_memory(err, errlen);
		ticks += le16(data + at + 2);
	}
	ticks = (ticks * 1000000 + rate / 2) / rate;
	if (ticks > s->length)
		s->length = ticks;
	return 1;
}

static int has_extension(const char *name, const char *extension)
{
	size_t n = strlen(name), e = strlen(extension);

	if (n < e)
		return 0;
	for (size_t i = 0; i < e; i++)
		if (tolower((unsigned char) name[n - e + i]) != extension[i])
			return 0;
	return 1;
}

int adl_import(const char *name, const uint8_t *data, size_t size,
	const struct adl_import_options *options, struct adl_stream *s, char *err, size_t errlen)
{
	uint32_t rate = options ? options->imf_rate : 0;

	if (size >= 8 && memcmp(data, "DBRAWOPL", 8) == 0)
		return adl_import_dro(data, size, s, err, errlen);
	if (has_extension(name, ".imf") || has_extension(name, ".wlf")) {
		if (rate == 0)
			rate = has_extension(name, ".wlf") ? 700 : 560;
		return adl_import_imf(data, size, rate, s, err, errlen);
	}
	adl_stream_init(s, ADL_OPL2, "?");
	return fail(err, errlen, "%s: format not recognised (DRO by its signature; IMF by .imf or .wlf)", name);
}
