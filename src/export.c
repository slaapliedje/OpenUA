#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "export.h"
#include "render.h"

#define CHIP_RATE   49716     /* the OPL's own rate: rendering here needs no resampling */
#define ZEROS       16        /* zero crossings of the filter on each side */
#define PHASES      512       /* kernel table steps per input sample */

static int fail(char *err, size_t errlen, const char *format, ...)
{
	va_list args;

	va_start(args, format);
	vsnprintf(err, errlen, format, args);
	va_end(args);
	return 0;
}

/* to the nearest even number */
static size_t even(double x)
{
	return x <= 0 ? 0 : (size_t) floor(x / 2 + 0.5) * 2;
}

/* The chip's output at one rate, as floats, one plane a channel, and how to read it around
 * the loop. */
struct source {
	float *plane[2];
	long frames;
	long loop_start, loop_end;     /* input samples; loop_end 0 for none */
};

static float sample_at(const struct source *src, int c, long k)
{
	if (k < 0)
		return 0;
	if (src->loop_end && k >= src->loop_end)
		k = src->loop_start + (k - src->loop_start) % (src->loop_end - src->loop_start);
	return k < src->frames ? src->plane[c][k] : 0;
}

/* A low-pass windowed sinc for the cut-off fc (cycles a input sample), tabulated over its
 * half-width. */
struct kernel {
	float *table;
	int width;                     /* input samples each side */
};

static int make_kernel(struct kernel *k, double fc)
{
	k->width = (int) ceil(ZEROS / (2 * fc));
	k->table = malloc(((size_t) k->width * PHASES + 2) * sizeof *k->table);
	if (k->table == NULL)
		return 0;
	for (int i = 0; i <= k->width * PHASES + 1; i++) {
		double x = (double) i / PHASES, u = x / k->width;
		double sinc = x == 0 ? 1 : sin(2 * M_PI * fc * x) / (2 * M_PI * fc * x);
		double blackman = u >= 1 ? 0 : 0.42 + 0.5 * cos(M_PI * u) + 0.08 * cos(2 * M_PI * u);

		k->table[i] = (float) (2 * fc * sinc * blackman);
	}
	return 1;
}

static double kernel_at(const struct kernel *k, double x)
{
	double at = fabs(x) * PHASES;
	long i = (long) at;

	if (i >= (long) k->width * PHASES)
		return 0;
	return k->table[i] + (k->table[i + 1] - k->table[i]) * (at - (double) i);
}

static double resample(const struct source *src, const struct kernel *k, int c, double t)
{
	long first = (long) floor(t) - k->width + 1, last = (long) floor(t) + k->width;
	double sum = 0;

	for (long i = first; i <= last; i++)
		sum += sample_at(src, c, i) * kernel_at(k, t - (double) i);
	return sum;
}

static uint32_t next_random(uint32_t *state)
{
	*state ^= *state << 13;
	*state ^= *state >> 17;
	*state ^= *state << 5;
	return *state;
}

int adl_export(const struct adl_stream *s, const struct adl_export_options *o,
	struct adl_export *out, char *err, size_t errlen)
{
	struct adl_stream window = *s;
	struct adl_pcm pcm;
	struct source src = { { NULL, NULL }, 0, 0, 0 };
	struct kernel kernel = { NULL, 0 };
	uint64_t loop_start = s->loop_start, loop_end = s->loop_end, end;
	size_t frames, mixed_frames = 0, out_loop_start = 0, out_loop_length = 0;
	double *mixed = NULL, peak = 0, unity, gain;
	int ok = 0;
	uint32_t random = 0x2545f491;

	memset(out, 0, sizeof *out);
	if (o->channels < 1 || o->channels > 2 || (o->bits != 8 && o->bits != 16) || o->rate < 1000)
		return fail(err, errlen, "unsupported output: %d channels, %d bits, %u Hz",
			o->channels, o->bits, (unsigned) o->rate);
	if (o->loop_end) {
		loop_start = o->loop_start;
		loop_end = o->loop_end;
	}
	if (loop_end && (loop_start >= loop_end || loop_end > s->length))
		return fail(err, errlen, "the loop must lie inside the song (%.3f s)", s->length / 1e6);
	end = loop_end ? loop_end : o->end ? o->end : s->length + o->tail;

	/* the chip at its own rate, up to the end of the loop or the song */
	window.length = end;
	if (!adl_render(&window, CHIP_RATE, 0, &pcm))
		return fail(err, errlen, "out of memory");
	src.frames = (long) pcm.frames;
	for (int c = 0; c < o->channels; c++) {
		if ((src.plane[c] = malloc(pcm.frames * sizeof *src.plane[c] + 1)) == NULL)
			goto out_of_memory;
		for (size_t i = 0; i < pcm.frames; i++) {
			const int16_t *f = &pcm.samples[i * 2];

			/* an OPL2 is mono: its right output is the left one sample late */
			if (o->channels == 2)
				src.plane[c][i] = f[c];
			else
				src.plane[c][i] = s->chip == ADL_OPL2 ? f[0] : (f[0] + f[1]) / 2.0f;
		}
	}
	adl_pcm_free(&pcm);

	if (loop_end) {
		src.loop_start = (long) floor(loop_start * (double) CHIP_RATE / 1e6 + 0.5);
		src.loop_end = (long) floor(loop_end * (double) CHIP_RATE / 1e6 + 0.5);
		if (src.loop_end > src.frames)
			src.loop_end = src.frames;
		out_loop_start = even(loop_start * (double) o->rate / 1e6);
		out_loop_length = even((loop_end - loop_start) * (double) o->rate / 1e6);
		if (out_loop_length == 0 || src.loop_end <= src.loop_start)
			goto too_short;
		frames = out_loop_start + out_loop_length;
	} else {
		frames = (size_t) ceil(end * (double) o->rate / 1e6);
	}
	if (frames == 0)
		goto too_short;

	if (!make_kernel(&kernel, 0.5 * 0.91 * (o->rate < CHIP_RATE ? (double) o->rate / CHIP_RATE : 1)))
		goto out_of_memory;
	if ((mixed = malloc(frames * (size_t) o->channels * sizeof *mixed)) == NULL)
		goto out_of_memory;
	mixed_frames = frames;
	for (size_t n = 0; n < frames; n++) {
		double t;

		/* the intro and the loop each map onto whole output samples */
		if (!loop_end)
			t = n * (double) CHIP_RATE / o->rate;
		else if (n < out_loop_start)
			t = n * (double) src.loop_start / out_loop_start;
		else
			t = src.loop_start + (n - out_loop_start)
				* (double) (src.loop_end - src.loop_start) / out_loop_length;
		for (int c = 0; c < o->channels; c++) {
			double v = resample(&src, &kernel, c, t);

			mixed[n * o->channels + c] = v;
			if (fabs(v) > peak)
				peak = fabs(v);
		}
	}

	/* gain from the chip's full scale (32768) to the target's */
	unity = (o->bits == 8 ? 128.0 : 32768.0) / 32768.0;
	if (o->normalize && peak > 0)
		gain = (o->bits == 8 ? 127.0 : 32767.0) * 0.98 / peak;
	else
		gain = unity * pow(10, o->gain_db / 20);
	out->gain_db = 20 * log10(gain / unity);

	/* a song that ends loses the silence after its last sound */
	if (!loop_end) {
		size_t last = 0;

		for (size_t i = 0; i < frames * (size_t) o->channels; i++)
			if (fabs(mixed[i] * gain) >= 0.5)
				last = i / (size_t) o->channels + 1;
		/* up to a whole word */
		frames = (last + 1) & ~(size_t) 1;
		if (frames == 0)
			frames = 2;
	}

	if ((out->samples = calloc(frames * (size_t) o->channels, sizeof *out->samples)) == NULL)
		goto out_of_memory;
	for (size_t i = 0; i < frames * (size_t) o->channels; i++) {
		double v = i < mixed_frames * (size_t) o->channels ? mixed[i] * gain : 0;
		long q, max = o->bits == 8 ? 127 : 32767;

		if (o->dither) {
			double a = next_random(&random) / 4294967296.0, b = next_random(&random) / 4294967296.0;

			v += a - b;
		}
		q = lround(v);
		if (q > max || q < -max - 1) {
			q = q > max ? max : -max - 1;
			out->clipped++;
		}
		out->samples[i] = (int16_t) q;
	}
	out->frames = frames;
	out->rate = o->rate;
	out->channels = o->channels;
	out->bits = o->bits;
	if (loop_end) {
		out->loop_start = out_loop_start;
		out->loop_end = out_loop_start + out_loop_length;
	}
	ok = 1;
	goto done;

too_short:
	fail(err, errlen, "nothing to export: the song or its loop is shorter than two samples");
	goto done;
out_of_memory:
	fail(err, errlen, "out of memory");
done:
	adl_pcm_free(&pcm);
	free(src.plane[0]);
	free(src.plane[1]);
	free(kernel.table);
	free(mixed);
	if (!ok)
		adl_export_free(out);
	return ok;
}

void adl_export_free(struct adl_export *e)
{
	free(e->samples);
	e->samples = NULL;
	e->frames = 0;
}

/* ---- Files ---- */

static void be16(uint8_t *p, uint32_t v) { p[0] = (uint8_t) (v >> 8), p[1] = (uint8_t) v; }
static void be32(uint8_t *p, uint32_t v) { be16(p, v >> 16), be16(p + 2, v); }
static void le16(uint8_t *p, uint32_t v) { p[0] = (uint8_t) v, p[1] = (uint8_t) (v >> 8); }
static void le32(uint8_t *p, uint32_t v) { le16(p, v), le16(p + 2, v >> 16); }

/* The samples as signed bytes, or 16-bit words big- or little-endian, or unsigned bytes. */
static int write_samples(FILE *f, const struct adl_export *e, int little, int unsigned8)
{
	size_t count = e->frames * (size_t) e->channels;

	for (size_t i = 0; i < count; i++) {
		uint8_t b[2];
		int16_t v = e->samples[i];

		if (e->bits == 8) {
			b[0] = (uint8_t) (unsigned8 ? v + 128 : v);
			if (fwrite(b, 1, 1, f) != 1)
				return 0;
		} else {
			if (little)
				le16(b, (uint16_t) v);
			else
				be16(b, (uint16_t) v);
			if (fwrite(b, 1, 2, f) != 2)
				return 0;
		}
	}
	return 1;
}

static size_t data_bytes(const struct adl_export *e)
{
	return e->frames * (size_t) e->channels * (size_t) (e->bits / 8);
}

int adl_export_write(const char *path, const struct adl_export *e, enum adl_pcm_format format,
	char *err, size_t errlen)
{
	uint8_t h[80];
	size_t header = 0, bytes = data_bytes(e);
	int little = 0, unsigned8 = 0, ok;
	FILE *f;

	memset(h, 0, sizeof h);
	switch (format) {
	case ADL_FORMAT_ADPC:
		memcpy(h, "ADPC", 4);
		be16(h + 4, 1);
		be16(h + 6, (uint32_t) e->channels);
		be16(h + 8, (uint32_t) e->bits);
		be16(h + 10, e->loop_end ? 1 : 0);
		be32(h + 12, e->rate);
		be32(h + 16, (uint32_t) e->frames);
		be32(h + 20, (uint32_t) e->loop_start);
		be32(h + 24, (uint32_t) e->loop_end);
		be32(h + 28, 32);
		header = 32;
		break;
	case ADL_FORMAT_U6PC:
		if (e->channels != 1 || e->bits != 8)
			return fail(err, errlen, "U6PC holds 8-bit mono only");
		memcpy(h, "U6PC", 4);
		be32(h + 4, e->rate);
		be32(h + 8, (uint32_t) e->frames);
		be32(h + 12, (uint32_t) e->loop_start);
		header = 16;
		break;
	case ADL_FORMAT_8SVX: {
		uint32_t one_shot = (uint32_t) (e->loop_end ? e->loop_start : e->frames);
		uint32_t repeat = (uint32_t) (e->loop_end ? e->loop_end - e->loop_start : 0);

		if (e->channels != 1 || e->bits != 8)
			return fail(err, errlen, "8SVX holds 8-bit mono only");
		if (e->rate > 65535)
			return fail(err, errlen, "8SVX holds rates up to 65535 Hz");
		memcpy(h, "FORM", 4);
		be32(h + 4, (uint32_t) (4 + 8 + 20 + 8 + bytes + (bytes & 1)));
		memcpy(h + 8, "8SVX", 4);
		memcpy(h + 12, "VHDR", 4);
		be32(h + 16, 20);
		be32(h + 20, one_shot);
		be32(h + 24, repeat);
		be32(h + 28, 0);              /* samples a cycle: not an instrument */
		be16(h + 32, e->rate);
		h[34] = 1;                    /* one octave */
		h[35] = 0;                    /* no compression */
		be32(h + 36, 0x10000);        /* full volume */
		memcpy(h + 40, "BODY", 4);
		be32(h + 44, (uint32_t) bytes);
		header = 48;
		break;
	}
	case ADL_FORMAT_RAW:
		break;
	case ADL_FORMAT_WAV: {
		uint32_t frame_bytes = (uint32_t) (e->channels * e->bits / 8);
		size_t smpl = e->loop_end ? 8 + 60 : 0;

		memcpy(h, "RIFF", 4);
		le32(h + 4, (uint32_t) (4 + 24 + smpl + 8 + bytes + (bytes & 1)));
		memcpy(h + 8, "WAVEfmt ", 8);
		le32(h + 16, 16);
		le16(h + 20, 1);
		le16(h + 22, (uint32_t) e->channels);
		le32(h + 24, e->rate);
		le32(h + 28, e->rate * frame_bytes);
		le16(h + 32, frame_bytes);
		le16(h + 34, (uint32_t) e->bits);
		header = 36;
		little = 1;
		unsigned8 = 1;
		break;
	}
	}

	if ((f = fopen(path, "wb")) == NULL)
		return fail(err, errlen, "%s: cannot create it", path);
	ok = fwrite(h, 1, header, f) == header;
	if (ok && format == ADL_FORMAT_WAV && e->loop_end) {
		/* a sampler chunk, so sound editors show the loop */
		uint8_t smpl[68] = { 0 };

		memcpy(smpl, "smpl", 4);
		le32(smpl + 4, 60);
		le32(smpl + 16, (uint32_t) (1e9 / e->rate));
		le32(smpl + 20, 60);
		le32(smpl + 36, 1);
		le32(smpl + 52, (uint32_t) e->loop_start);
		le32(smpl + 56, (uint32_t) e->loop_end - 1);
		ok = fwrite(smpl, 1, sizeof smpl, f) == sizeof smpl;
	}
	if (ok && format == ADL_FORMAT_WAV) {
		uint8_t data[8];

		memcpy(data, "data", 4);
		le32(data + 4, (uint32_t) bytes);
		ok = fwrite(data, 1, 8, f) == 8;
	}
	ok = ok && write_samples(f, e, little, unsigned8);
	if (ok && (bytes & 1) && (format == ADL_FORMAT_8SVX || format == ADL_FORMAT_WAV))
		ok = fputc(0, f) != EOF;
	if (fclose(f) != 0)
		ok = 0;
	if (!ok)
		return fail(err, errlen, "%s: write failed", path);
	return 1;
}
