#include <stdlib.h>
#include <string.h>

#include "stream.h"

void adl_stream_init(struct adl_stream *s, enum adl_chip chip, const char *format)
{
	memset(s, 0, sizeof *s);
	s->chip = chip;
	strncpy(s->format, format, sizeof s->format - 1);
}

void adl_stream_free(struct adl_stream *s)
{
	free(s->writes);
	s->writes = NULL;
	s->count = s->capacity = 0;
}

int adl_stream_add(struct adl_stream *s, uint64_t time, uint16_t reg, uint8_t value)
{
	if (s->count == s->capacity) {
		size_t capacity = s->capacity ? s->capacity * 2 : 1024;
		struct adl_write *grown = realloc(s->writes, capacity * sizeof *grown);

		if (grown == NULL)
			return 0;
		s->writes = grown;
		s->capacity = capacity;
	}
	/* member by member: Open Watcom has no compound literals */
	s->writes[s->count].time = time;
	s->writes[s->count].reg = reg;
	s->writes[s->count].value = value;
	s->count++;
	if (time > s->length)
		s->length = time;
	return 1;
}

const char *adl_chip_name(enum adl_chip chip)
{
	switch (chip) {
	case ADL_OPL2: return "OPL2";
	case ADL_DUAL_OPL2: return "dual OPL2";
	case ADL_OPL3: return "OPL3";
	}
	return "?";
}
