#include <stdlib.h>

#include "opl3.h"
#include "render.h"

/* An OPL2 stream runs on an OPL3 left in its OPL2 mode, which plays the same on both outputs.
 * A dual OPL2 stream runs on two, the first heard on the left and the second on the right. */
int adl_render(const struct adl_stream *s, uint32_t rate, uint64_t tail, struct adl_pcm *out)
{
	opl3_chip *chips;
	int nchips = s->chip == ADL_DUAL_OPL2 ? 2 : 1;
	size_t next = 0;

	out->rate = rate;
	out->frames = (size_t) (((s->length + tail) * rate + 999999) / 1000000);
	out->samples = malloc(out->frames * 2 * sizeof *out->samples + 1);
	chips = calloc((size_t) nchips, sizeof *chips);
	if (out->samples == NULL || chips == NULL) {
		free(chips);
		adl_pcm_free(out);
		return 0;
	}
	for (int c = 0; c < nchips; c++)
		OPL3_Reset(&chips[c], rate);
	for (size_t frame = 0; frame < out->frames; frame++) {
		uint64_t now = (uint64_t) frame * 1000000 / rate;
		int16_t buf[2];

		for (; next < s->count && s->writes[next].time <= now; next++) {
			const struct adl_write *w = &s->writes[next];

			switch (s->chip) {
			case ADL_OPL2:
				if (w->reg < 0x100)
					OPL3_WriteReg(&chips[0], w->reg, w->value);
				break;
			case ADL_DUAL_OPL2:
				OPL3_WriteReg(&chips[w->reg >> 8], w->reg & 0xff, w->value);
				break;
			case ADL_OPL3:
				OPL3_WriteReg(&chips[0], w->reg, w->value);
				break;
			}
		}
		OPL3_GenerateResampled(&chips[0], buf);
		out->samples[frame * 2] = buf[0];
		out->samples[frame * 2 + 1] = buf[1];
		if (nchips == 2) {
			OPL3_GenerateResampled(&chips[1], buf);
			out->samples[frame * 2 + 1] = buf[1];
		}
	}
	free(chips);
	return 1;
}

void adl_pcm_free(struct adl_pcm *pcm)
{
	free(pcm->samples);
	pcm->samples = NULL;
	pcm->frames = 0;
}
