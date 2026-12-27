#include <stdio.h>

#include "wav.h"

static void put16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t) v;
	p[1] = (uint8_t) (v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
	put16(p, (uint16_t) v);
	put16(p + 2, (uint16_t) (v >> 16));
}

int adl_write_wav(const char *path, const struct adl_pcm *pcm)
{
	uint32_t bytes = (uint32_t) (pcm->frames * 4);
	uint8_t header[44] = "RIFF....WAVEfmt ";
	FILE *f = fopen(path, "wb");
	int ok;

	if (f == NULL)
		return 0;
	put32(header + 4, 36 + bytes);
	put32(header + 16, 16);
	put16(header + 20, 1);              /* PCM */
	put16(header + 22, 2);
	put32(header + 24, pcm->rate);
	put32(header + 28, pcm->rate * 4);
	put16(header + 32, 4);
	put16(header + 34, 16);
	header[36] = 'd';
	header[37] = 'a';
	header[38] = 't';
	header[39] = 'a';
	put32(header + 40, bytes);
	ok = fwrite(header, 1, sizeof header, f) == sizeof header;
	for (size_t i = 0; ok && i < pcm->frames * 2; i++) {
		uint8_t sample[2];

		put16(sample, (uint16_t) pcm->samples[i]);
		ok = fwrite(sample, 1, 2, f) == 2;
	}
	return fclose(f) == 0 && ok;
}
