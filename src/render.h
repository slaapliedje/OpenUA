/* Renders a register-write stream to PCM with Nuked OPL3, offline. */
#ifndef ADL_RENDER_H
#define ADL_RENDER_H

#include "stream.h"

struct adl_pcm {
	int16_t *samples;  /* interleaved left, right */
	size_t frames;
	uint32_t rate;
};

/* Renders the stream, then tail microseconds more for notes to die away. Each write lands on
 * the first output frame at or after its time. Returns 0 when out of memory. */
int adl_render(const struct adl_stream *s, uint32_t rate, uint64_t tail, struct adl_pcm *out);
void adl_pcm_free(struct adl_pcm *pcm);

#endif
