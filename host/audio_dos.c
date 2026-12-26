/*
 * uavm audio on DOS: none yet (ADR-0029's first milestone). The guest's
 * open is refused, so the engine runs silent, as with UAVM_NOSOUND.
 */
#include "uavm.h"

long audio_open(int rate, int channels) { (void)rate; (void)channels; return 0; }
void audio_write(uint32_t guest, uint32_t bytes) { (void)guest; (void)bytes; }
long audio_queued(void) { return 0; }
void audio_close(void) { }
