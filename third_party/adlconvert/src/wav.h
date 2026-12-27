#ifndef ADL_WAV_H
#define ADL_WAV_H

#include "render.h"

/* Writes 16-bit stereo PCM as a WAV file; returns 0 on an I/O error. */
int adl_write_wav(const char *path, const struct adl_pcm *pcm);

#endif
