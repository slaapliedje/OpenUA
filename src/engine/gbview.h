/*
 * gbview.h — the 3D view of Champions and Death Knights of Krynn drawn
 * as the games draw it (ADR-0026): an 11 x 11 grid of 8 x 8 tiles
 * (8X8D<a>.DAX) laid in per wall type and view position from
 * WALLDEF<a>.DAX, far to near, over the sky/ground backdrop (Champions'
 * SKY.DAX 250..252, Death Knights' SKYGRND.DAX 1..2; `dkk` picks Death
 * Knights' tile numbering and backdrop). Plain C99 with no engine, shim
 * or platform headers, so it builds on the host for tests/test_gbview.py;
 * the caller reads the files and supplies the map.
 *
 * tools/gbdaxwall.py is the reference (its docstring has the formats and
 * the source, COAB's ovr031/ovr038).
 */
#ifndef ENGINE_GBVIEW_H
#define ENGINE_GBVIEW_H

#define GBV1_SIDE    88            /* the window, pixels a side          */
#define GBV1_TILES   256           /* tiles a symbol set holds, at most
                                      * (Champions 70, Death Knights 256) */
#define GBV1_CLEAR   0xff          /* a transparent tile pixel           */

typedef struct {
	short h, w;                     /* 0 h: none                          */
	unsigned char px[88 * 88];      /* EGA index, as stored (13 included) */
} gbv1_pic;

typedef struct {
	unsigned char def[3][5][156];   /* tile ids per set, wall type, index */
	unsigned char have[3];
	unsigned char *tile[5];         /* per symbol set: ntile * 64 bytes,
	                                 * malloc'd by gbv1_symbols (a 4 MB ST
	                                 * has no 80 KB block for 5 x 256)    */
	unsigned short ntile[5];
	gbv1_pic sky[3];                /* SKY.DAX 250, 251, 252; Death
	                                 * Knights: -, SKYGRND 1, SKYGRND 2  */
	unsigned char dkk;              /* Death Knights' numbering, backdrop */
} gbv1_art;

/* Decode an 8X8D block (17-byte header, h 8, w 1, n items, 4 bits a pixel,
 * colour 13 transparent; Death Knights' 256-tile blocks say 0xff) into
 * `out` (n * 64 bytes, room for `max` tiles): the tile count, or -1 when
 * it is not such a block. */
int gbv1_tiles(const unsigned char *blk, long len, unsigned char *out, int max);

/* Free the tiles gbv1_symbols allocated (a zeroed gbv1_art has none). */
void gbv1_release(gbv1_art *a);

/* Decode a one-frame DAX picture (SKY.DAX) into `p`: 0, or -1. */
int gbv1_picture(const unsigned char *blk, long len, gbv1_pic *p);

/* LoadWalldef: a WALLDEF block (n x 780 bytes) into sets set..set+n-1,
 * its ids past 0x2D shifted for a group loaded past set 1. The count of
 * sets it filled, or -1. */
int gbv1_walldef(gbv1_art *a, int set, const unsigned char *defs, long len);

/* Death Knights' LoadWalldef(0, ...) (GAME.OVR 0x3a8xx): a block of up
 * to three sets into sets 0.., ids as stored. Sets `dkk`. The count, or
 * -1. Its tiles go to symbol set 0 (gbv1_symbols): every id 1..255 is
 * that block's tile of the same number (Put8x8Symbol 0x3d912). */
int gbv1_walldef_dkk(gbv1_art *a, const unsigned char *defs, long len);

/* Load symbol set s (0..4) from an 8X8D block: 0, or -1. */
int gbv1_symbols(gbv1_art *a, int s, const unsigned char *blk, long len);

/* The wall slot (0 open, 1..15) on edge d (0 N, 2 E, 4 S, 6 W) of the
 * square (x, y), x east, y south; the caller wraps or clamps. */
typedef unsigned (*gbv1_wall_fn)(void *ctx, int x, int y, int d);

/* Draw3dWorld for the party at (x, y) facing d into `out`, 88 x 88 EGA
 * indices a row at a time. `sky` is the sky's EGA colour, `outdoor` the
 * square's descriptor below 0x80, `hour` the clock's (for the sun). */
void gbv1_draw(const gbv1_art *a, gbv1_wall_fn wall, void *ctx,
               int x, int y, int d, int sky, int outdoor, int hour,
               unsigned char *out);

/* The sky's EGA colour for a sky cell's value (Champions: 0x4bfd
 * outdoors, 0x4bfe indoors, COAB ovr029 sky_colours; Death Knights the
 * other way round, GAME.OVR 0x39031, the same table at DS:0x696). */
int gbv1_sky_colour(unsigned v);

#endif
