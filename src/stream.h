/* The register-write stream: the toolkit's lowest-level representation of OPL music. Every
 * importer produces one and every renderer and analyser reads one, so a game whose own driver
 * can be recorded (DOSBox's DRO capture, a harness around a decompiled driver) needs no
 * importer of its own.
 */
#ifndef ADL_STREAM_H
#define ADL_STREAM_H

#include <stddef.h>
#include <stdint.h>

/* The chips the stream was written for. */
enum adl_chip {
	ADL_OPL2,          /* one YM3812 */
	ADL_DUAL_OPL2,     /* two, as on the Sound Blaster Pro 1: chip 0 left, chip 1 right */
	ADL_OPL3,          /* one YMF262, both register banks */
};

/* One register write. reg is 0x000-0x0ff for the first bank (or chip 0), 0x100-0x1ff for the
 * OPL3's second bank (or chip 1 of a dual OPL2). */
struct adl_write {
	uint64_t time;     /* microseconds from the start */
	uint16_t reg;
	uint8_t value;
};

struct adl_stream {
	enum adl_chip chip;
	struct adl_write *writes;
	size_t count, capacity;
	uint64_t length;   /* microseconds; at least the time of the last write */
	/* A song that repeats forever plays from loop_end back to loop_start; loop_end is 0 for
	 * one that does not. */
	uint64_t loop_start, loop_end;
	char format[16];   /* what it was imported from, for reports */
};

void adl_stream_init(struct adl_stream *s, enum adl_chip chip, const char *format);
void adl_stream_free(struct adl_stream *s);
/* Appends a write; times must not go backwards. Returns 0 when out of memory. */
int adl_stream_add(struct adl_stream *s, uint64_t time, uint16_t reg, uint8_t value);
const char *adl_chip_name(enum adl_chip chip);

#endif
