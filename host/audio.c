/*
 * uavm audio: the guest renders its own sound (platform/vm/sound_vm.c,
 * FRUA's mixer) and queues signed 8-bit frames here; SDL plays them at
 * the rate the guest asked for and plays silence when the queue runs dry.
 *
 * UAVM_NOSOUND=1 runs silent (the guest's open is refused);
 * UAVM_SNDREC=file keeps a copy of every byte queued, to check the sound
 * without listening (signed 8-bit, the channels interleaved).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>

#include "uavm.h"

static SDL_AudioDeviceID s_dev;
static FILE *s_rec;
static int s_rate, s_channels;
static int8_t s_mixbuf[16384];

long audio_open(int rate, int channels)
{
	SDL_AudioSpec want, have;

	if (s_dev != 0 || getenv("UAVM_NOSOUND") != NULL)
		return 0;
	if (rate < 4000 || rate > 96000 || channels < 1 || channels > 2)
		return 0;
	if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
		fprintf(stderr, "uavm: no audio: %s\n", SDL_GetError());
		return 0;
	}
	SDL_zero(want);
	want.freq = rate;
	want.format = AUDIO_S8;
	want.channels = (Uint8)channels;
	want.samples = 512;
	/* no changes allowed: SDL converts to what the device takes */
	s_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
	if (s_dev == 0) {
		fprintf(stderr, "uavm: no audio device: %s\n", SDL_GetError());
		return 0;
	}
	if (getenv("UAVM_SNDREC") != NULL)
		s_rec = fopen(getenv("UAVM_SNDREC"), "wb");
	SDL_PauseAudioDevice(s_dev, 0);
	s_rate = rate;
	s_channels = channels;
	return rate;
}

void audio_write(uint32_t guest, uint32_t bytes)
{
	if (s_dev == 0 || bytes == 0 || !in_ram(guest, bytes))
		return;
	/* the AdLib music (opl.c) added in, a piece at a time */
	while (bytes > 0) {
		uint32_t n = bytes < sizeof s_mixbuf ? bytes : (uint32_t)sizeof s_mixbuf;

		n -= n % (uint32_t)s_channels;
		if (n == 0)
			break;
		memcpy(s_mixbuf, g_ram + guest, n);
		opl_mix(s_mixbuf, n / (uint32_t)s_channels, s_channels, s_rate);
		SDL_QueueAudio(s_dev, s_mixbuf, n);
		if (s_rec != NULL)
			fwrite(s_mixbuf, 1, n, s_rec), fflush(s_rec);
		guest += n;
		bytes -= n;
	}
}

long audio_queued(void)
{
	return s_dev != 0 ? (long)SDL_GetQueuedAudioSize(s_dev) : 0;
}

void audio_close(void)
{
	if (s_dev != 0)
		SDL_CloseAudioDevice(s_dev);
	s_dev = 0;
	if (s_rec != NULL)
		fclose(s_rec);
	s_rec = NULL;
}
