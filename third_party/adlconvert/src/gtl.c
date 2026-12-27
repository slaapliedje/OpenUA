#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gtl.h"

static int fail(char *err, size_t errlen, const char *format, ...)
{
	va_list args;

	va_start(args, format);
	vsnprintf(err, errlen, format, args);
	va_end(args);
	return 0;
}

int adl_gtl_parse(const uint8_t *data, size_t size, struct adl_gtl *gtl, char *err, size_t errlen)
{
	size_t entries = 0, at;

	memset(gtl, 0, sizeof *gtl);
	for (at = 0; ; at += 6, entries++) {
		if (at + 2 > size)
			return fail(err, errlen, "timbre directory has no end");
		if (data[at] == 0xff && data[at + 1] == 0xff)
			break;
		if (at + 6 > size)
			return fail(err, errlen, "timbre directory has no end");
	}
	if ((gtl->file = malloc(size)) == NULL
		|| (entries && (gtl->timbres = calloc(entries, sizeof *gtl->timbres)) == NULL))
		return fail(err, errlen, "out of memory");
	memcpy(gtl->file, data, size);
	for (size_t i = 0; i < entries; i++) {
		const uint8_t *e = data + i * 6;
		uint32_t offset = (uint32_t) e[2] | (uint32_t) e[3] << 8 | (uint32_t) e[4] << 16
			| (uint32_t) e[5] << 24;
		struct adl_timbre *t = &gtl->timbres[i];

		if ((size_t) offset + 2 > size)
			return fail(err, errlen, "timbre %u:%u lies past the end of the file", e[1], e[0]);
		t->patch = e[0];
		t->bank = e[1];
		t->size = (uint16_t) (data[offset] | data[offset + 1] << 8);
		t->data = gtl->file + offset;
		if (t->size < 2 || (size_t) offset + t->size > size)
			return fail(err, errlen, "timbre %u:%u runs past the end of the file", t->bank, t->patch);
		gtl->count++;
	}
	return 1;
}

void adl_gtl_free(struct adl_gtl *gtl)
{
	free(gtl->file);
	free(gtl->timbres);
	memset(gtl, 0, sizeof *gtl);
}

const struct adl_timbre *adl_gtl_find(const struct adl_gtl *gtl, uint8_t bank, uint8_t patch)
{
	for (size_t i = 0; i < gtl->count; i++)
		if (gtl->timbres[i].bank == bank && gtl->timbres[i].patch == patch)
			return &gtl->timbres[i];
	return NULL;
}
