/* Importers: each turns a file's bytes into a register-write stream. */
#ifndef ADL_IMPORT_H
#define ADL_IMPORT_H

#include "stream.h"

/* What an importer may need beyond the bytes. */
struct adl_import_options {
	uint32_t imf_rate;   /* IMF ticks a second; 0 picks one from the file name */
};

/* Each returns 1, or 0 with a message in err. The stream is initialised by the importer and
 * must be freed by the caller either way. */
int adl_import_dro(const uint8_t *data, size_t size, struct adl_stream *s, char *err, size_t errlen);
int adl_import_imf(const uint8_t *data, size_t size, uint32_t rate, struct adl_stream *s,
	char *err, size_t errlen);

/* Picks the importer by the file's signature, then its name. */
int adl_import(const char *name, const uint8_t *data, size_t size,
	const struct adl_import_options *options, struct adl_stream *s, char *err, size_t errlen);

#endif
