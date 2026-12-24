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

/* FIGHTS (gbdaaart.py's docstring): a game's combat archives share one
 * 32-colour palette, its EGA half drawn at CLUT 144..159 and its own
 * sixteen at 160..175 (index % 16). `cols` the 32 Amiga RGB4 words of an
 * image block (at block + 9): each colour's CLUT entry into `slot`, 0, or
 * GBDAA_EFORMAT when two own colours fall on one entry
 * (gbdaaart.combat_slots). */
int gbdaa_combat_slots(const unsigned char *cols, unsigned char slot[32]);

/* Death Knights' wilderness floor: its first 38 tiles, as many as DOS's
 * WILDCOM has (gbdaaart.DKK_WILD). */
#define GBDAA_DKK_WILD_N 38

/* A DUNGCOM/WILDCOM/RANDCOM image block of 24 x 24 tiles over FRUA's set
 * `tmpl` (its palette entry first, reaching 144..175, then raw tiles), as
 * gbdaaart.combat_set: FRUA's tile k takes the block's tile order[k] (-1
 * keeps FRUA's), or tile k for every tile the block has when `order` is
 * NULL. Written to `out` (at least `tlen`): `tlen`, or a GBDAA_E code. */
long gbdaa_combat(const unsigned char *block, long len,
                  const unsigned char *tmpl, long tlen,
                  const signed char *order, unsigned norder,
                  unsigned char *out, long max);

/* A CPIC image block as a raw type-5 frame (gbdaaart.icon_entry): pixels
 * at their combat slots, 255 where the icon is see-through (colour 0 when
 * the palette's colour 1 is EGA blue, Champions; else 16). `out` NULL with
 * max 0 only measures. Its size, or a GBDAA_E code. */
long gbdaa_icon(const unsigned char *block, long len,
                unsigned char *out, long max);

#endif
