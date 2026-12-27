/* Target PCM: a stream rendered, resampled to a rate the target's sound hardware plays,
 * scaled and quantized, with its loop points kept.
 *
 * Both the Atari's DMA sound and the Amiga's Paula fetch words, so the length and the loop
 * points are kept to even sample counts. A loop is resampled as a loop: the filter reads past
 * its end into its start, so the seam has no click, and the loop's length is a whole number of
 * output samples (the time inside it is stretched by less than a sample to fit).
 */
#ifndef ADL_EXPORT_H
#define ADL_EXPORT_H

#include <stddef.h>
#include <stdint.h>

#include "stream.h"

struct adl_export_options {
	uint32_t rate;           /* output samples a second */
	int channels;            /* 1 or 2 */
	int bits;                /* 8 or 16 */
	int dither;              /* add triangular dither before rounding */
	int normalize;           /* scale the loudest sample to just under full scale */
	double gain_db;          /* otherwise this gain, from the chip's own full scale */
	uint64_t tail;           /* microseconds after a song that does not loop */
	/* Loop points in microseconds, overriding the stream's; loop_end 0 keeps the stream's. */
	uint64_t loop_start, loop_end;
	uint64_t end;            /* cut a song that does not loop here, if not 0 */
};

struct adl_export {
	int16_t *samples;        /* interleaved; 8-bit output holds -128..127 */
	size_t frames;
	uint32_t rate;
	int channels, bits;
	size_t loop_start, loop_end;  /* frames; loop_end 0 when it does not loop */
	double gain_db;          /* the gain applied, from the chip's full scale */
	size_t clipped;          /* samples that hit full scale */
};

int adl_export(const struct adl_stream *s, const struct adl_export_options *o,
	struct adl_export *out, char *err, size_t errlen);
void adl_export_free(struct adl_export *e);

enum adl_pcm_format {
	ADL_FORMAT_ADPC,   /* adlconvert's own header (docs/formats.md) */
	ADL_FORMAT_U6PC,   /* the u6e engine's music files: 8-bit mono */
	ADL_FORMAT_8SVX,   /* Amiga IFF 8SVX: 8-bit mono, the loop as its repeat part */
	ADL_FORMAT_RAW,    /* samples alone: signed, 16-bit big-endian */
	ADL_FORMAT_WAV,    /* to listen to: unsigned 8-bit or 16-bit little-endian */
};

int adl_export_write(const char *path, const struct adl_export *e, enum adl_pcm_format format,
	char *err, size_t errlen);

#endif
