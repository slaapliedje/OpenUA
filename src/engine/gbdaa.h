/*
 * gbdaa.h — the Amiga Gold Box art (.DAA: Champions and Death Knights of
 * Krynn) as the picture libraries FRUA's engine draws. Plain C99 with no
 * engine, shim or platform headers, so it builds on the host for
 * tests/test_gbdaa_c.py. tools/gbdaa.py (the format) and tools/gbdaaart.py
 * (the libraries) are the reference; their docstrings have the layouts.
 *
 * An archive is read a block at a time: gbdaa_table over its first bytes
 * (word 0, the data start, then the table) gives where each block lies, so
 * the engine reads only the packed bytes of the block it wants and
 * gbdaa_unpack unpacks them.
 */
#ifndef ENGINE_GBDAA_H
#define ENGINE_GBDAA_H

#define GBDAA_EFORMAT  -1       /* not an archive / block this reads */
#define GBDAA_EROOM    -2       /* `out` is too small                */

/* The 4 bytes a library ends with, past its declared size, when it holds
 * Amiga pictures (gbdaaart.TRAILER): the engine rebuilds one without them
 * once the design has the .DAA files. */
#define GBDAA_TRAILER  "Amga"

typedef struct {
	unsigned char id;
	unsigned char dos;          /* 1: the DOS run length, else ILBM ByteRun1 */
	long          off;          /* in the file                              */
	long          plen;         /* packed bytes                             */
	long          raw;          /* unpacked bytes (dos), 0 when not listed  */
} gbdaa_ent;

/* Where the table ends: word 0 of the archive (its first 2 bytes). */
long gbdaa_base(const unsigned char *head);

/* The archive's table, from its first `gbdaa_base` bytes and the file's
 * length: up to `max` entries in table order (an id listed twice is
 * listed twice; the first one is gbdaa.blocks'). Their count, or
 * GBDAA_EFORMAT. */
int gbdaa_table(const unsigned char *head, long hlen, long flen,
                gbdaa_ent *e, int max);

/* One block's packed bytes unpacked into `out`: its length, or a GBDAA_E
 * code (a DOS block that does not come to its listed size is EFORMAT). */
long gbdaa_unpack(const gbdaa_ent *e, const unsigned char *src,
                  unsigned char *out, long max);

/* A PIC or SPRIT block (`sprite`: from SPRIT*.DAA) as its nested TILE
 * library (gbdaaart.picture): its 32 colours at CLUT 32..63 (a sprite's
 * at 176..207), then each frame. `out` NULL with max 0 only measures.
 * Its size, or a GBDAA_E code. */
long gbdaa_picture(const unsigned char *block, long len, int sprite,
                   unsigned char *out, long max);

/* A BIGPIC block (an image of one item) as gbdaaart.bigpicture. */
long gbdaa_bigpicture(const unsigned char *block, long len,
                      unsigned char *out, long max);

#endif
