/*
 * gbdaxart.h — Champions' and Death Knights' pictures (.DAX blocks) as the
 * Mac GLIB picture libraries FRUA's engine draws. Plain C99 with no engine,
 * shim or platform headers, so it builds on the host for
 * tests/test_gbdaxart.py. tools/gbdaxart.py is the reference and its
 * docstring has the formats: a block is a frame count and per frame a
 * 4-byte delay, the 17-byte frame header and 4-bit pixels (a big picture:
 * one plain frame), a PIC frame after the first XORed with the first; a
 * picture is a nested "TILE" GLIB, entry 0 the 16 EGA colours at CLUT
 * 32..47, then each frame run-coded a row at a time.
 */
#ifndef ENGINE_GBDAXART_H
#define ENGINE_GBDAXART_H

#define GBDA_EFRAME  -1         /* not a block of frames this reads        */
#define GBDA_EROOM   -2         /* `out` is too small                      */

#define GBDA_HDR     16         /* a GLIB's header, before its offsets     */

/* One picture, its nested library, into `out` (room for `max`; NULL with
 * max 0 only measures). Its size, or a GBDA_E code. */
long gbda_picture(const unsigned char *block, long len,
                  unsigned char *out, long max);

/* One sprite (SPRIT*.DAX), as gbda_picture: colours at CLUT 176..191,
 * each frame transparent where the pixel is EGA 0 (method 23), 13 drawn
 * as 0, and placed
 * by its x and y (gbdaxart.sprite_entry). */
long gbda_sprite(const unsigned char *block, long len,
                 unsigned char *out, long max);

/* A combat floor (gbdaxart.combat_set): DUNGCOM.DAX's or WILDCOM.DAX's
 * block of 24 x 24 tiles over FRUA's own set of that kind (`tmpl`, a TILE
 * library: the palette, then raw tiles), copied into `out` with the EGA
 * colours at CLUT 144..159 (no FRUA floor tile uses them; FRUA's monster
 * icons are drawn there) and the block's tiles, 144 + index, in place of
 * the first. A block of no tiles leaves FRUA's tiles, with the colours.
 * With `order` (norder entries), FRUA's tile k takes the block's tile
 * order[k] instead, -1 keeping FRUA's (Champions' WILDCOM, gbda_cok_wild,
 * then its RANDCOM over that output, gbda_cok_rand).
 * `out` needs `tlen` bytes; returns tlen or a GBDA_E code. */
long gbda_combat(const unsigned char *block, long len,
                 const unsigned char *tmpl, long tlen,
                 const signed char *order, unsigned norder,
                 unsigned char *out, long max);

#define GBDA_COK_WILD_N 40
extern const signed char gbda_cok_wild[GBDA_COK_WILD_N];
extern const signed char gbda_cok_rand[GBDA_COK_WILD_N];

/* Death Knights' dungeon floor (gbdaxart.dkk_furniture), in place over a
 * gbda_combat output on FRUA's wilderness set: its table and chair, tiles
 * 38 and 39, put on the floor (tile 22) wherever they show FRUA's grass
 * (tile 37). Returns len or a GBDA_E code. */
long gbda_dkk_furniture(unsigned char *glib, long len);

/* The library's head: the GLIB header and offset table for `n` pictures
 * whose sizes are `size[]`, then entry 0, the id table (`id[k] + shift`
 * against entry k + 1), into `out`. Returns the bytes written; the
 * pictures follow in order. `out` needs GBDA_HDR + 4 * (n + 2) + 2 + 4 * n. */
long gbda_head(const unsigned *id, const long *size, unsigned n, unsigned shift,
               unsigned char *out);

/* A monster's combat icon (gbdaxart.icon_entry): one CPIC<n>.DAX block,
 * a plain frame, as a raw frame entry of FRUA's CPIC.CTL, 255 (clear)
 * where the pixel is EGA 0 and 144 + index elsewhere (the floor set's EGA
 * colours: FRUA draws a fight in its floor set's palette). Its size, or a
 * GBDA_E code; `out` NULL with max 0 only measures. */
long gbda_icon(const unsigned char *block, long len,
               unsigned char *out, long max);

/* The icon library's head (gbdaxart.icon_library): the GLIB header and
 * offsets for `n` icons of sizes `size[]`, entry 0 the id table (`id[k]`
 * against entry k + 2), entry 1 the EGA colours at CLUT 144..159; the
 * icons follow in order. `out` needs GBDA_HDR + 4 * (n + 3) + 2 + 4 * n
 * + 56. Returns the bytes written. */
long gbda_icon_head(const unsigned *id, const long *size, unsigned n,
                    unsigned char *out);

#endif
