/*
 * gbdaxart.c — .DAX pictures as GLIB picture libraries. See gbdaxart.h;
 * tools/gbdaxart.py is the reference, tests/test_gbdaxart.py holds the two
 * together byte for byte.
 */
#include <string.h>

#include "gbdaxart.h"

#define BASE   32               /* the CLUT entry EGA colour 0 goes to */
#define SBASE 176               /* ... in a sprite (gbdaxart.SPRITE_BASE) */
#define CBASE 144               /* ... in a fight: floor tiles and icons,
                                 * where FRUA's own monster icons are drawn
                                 * (gbdaxart.COMBAT_BASE) */

static const unsigned char k_ega[16][3] = {
	{ 0, 0, 0 }, { 0, 0, 170 }, { 0, 170, 0 }, { 0, 170, 170 },
	{ 170, 0, 0 }, { 170, 0, 170 }, { 170, 85, 0 }, { 170, 170, 170 },
	{ 85, 85, 85 }, { 85, 85, 255 }, { 85, 255, 85 }, { 85, 255, 255 },
	{ 255, 85, 85 }, { 255, 85, 255 }, { 255, 255, 85 }, { 255, 255, 255 }
};

typedef struct { unsigned char *out; long max, n; } wbuf;

static void put(wbuf *w, unsigned char b)
{
	if (w->out != NULL && w->n < w->max)
		w->out[w->n] = b;
	w->n++;
}

static void put16(wbuf *w, unsigned v) { put(w, (unsigned char)(v >> 8)); put(w, (unsigned char)v); }

static void put32(wbuf *w, unsigned long v)
{
	put16(w, (unsigned)(v >> 16));
	put16(w, (unsigned)v);
}

/* art_convert.packbits_row over one row of `w` pixels (BASE + index):
 * runs of 3+ break a literal, a run of 2 only when no literal is open,
 * literals cap at 128 */
/* The frame being written: a PIC frame after the first is XORed with the
 * first, all its bytes but the last (gbdaxart.frames) */
static const unsigned char *g_xor;
static long                 g_xorn;

static unsigned char byte(const unsigned char *p, long k)
{
	return (unsigned char)(g_xor != NULL && k < g_xorn - 1 ? p[k] ^ g_xor[k] : p[k]);
}

static unsigned char pix(const unsigned char *p, long i)
{
	unsigned char b = byte(p, i >> 1);

	return (unsigned char)(BASE + ((i & 1) ? (b & 15) : (b >> 4)));
}

static void packrow(wbuf *w, const unsigned char *p, long w0, long n)
{
	long i = 0, lit = -1;

	while (i < n) {
		long run = 1;

		while (i + run < n && pix(p, w0 + i + run) == pix(p, w0 + i) && run < 128)
			run++;
		if (run >= 3 || (run == 2 && lit < 0)) {
			if (lit >= 0) {         /* flush the literal */
				long j;

				for (j = lit; i - j > 128; j += 128) {
					long k;

					put(w, 127);
					for (k = 0; k < 128; k++)
						put(w, pix(p, w0 + j + k));
				}
				if (i > j) {
					long k;

					put(w, (unsigned char)(i - j - 1));
					for (k = j; k < i; k++)
						put(w, pix(p, w0 + k));
				}
				lit = -1;
			}
			put(w, (unsigned char)(257 - run));
			put(w, pix(p, w0 + i));
			i += run;
		} else {
			if (lit < 0)
				lit = i;
			i++;
			if (i - lit == 128) {
				long k;

				put(w, 127);
				for (k = lit; k < i; k++)
					put(w, pix(p, w0 + k));
				lit = -1;
			}
		}
	}
	if (lit >= 0) {
		long j, k;

		for (j = lit; n - j > 128; j += 128) {
			put(w, 127);
			for (k = 0; k < 128; k++)
				put(w, pix(p, w0 + j + k));
		}
		if (n > j) {
			put(w, (unsigned char)(n - j - 1));
			for (k = j; k < n; k++)
				put(w, pix(p, w0 + k));
		}
	}
}

/* art_convert.m23_encode, the linear layout, over one row: EGA 0 is
 * transparent (skips of up to 128), the rest literal runs of up to 127,
 * trailing transparency left to the row's end byte */
static unsigned ega(const unsigned char *p, long i)
{
	unsigned char b = p[i >> 1];

	return (i & 1) ? (b & 15u) : (b >> 4u);
}

static unsigned char spix(const unsigned char *p, long i)     /* 13 is black */
{
	unsigned v = ega(p, i);

	return (unsigned char)(SBASE + (v == 13 ? 0 : v));
}

static void m23row(wbuf *w, const unsigned char *p, long w0, long n)
{
	long k = 0, last = -1, run, j;

	for (j = 0; j < n; j++)
		if (ega(p, w0 + j))
			last = j;
	while (k <= last) {
		if (!ega(p, w0 + k)) {
			for (run = 0; k + run <= last && !ega(p, w0 + k + run); run++)
				;
			while (run) {
				long take = run < 128 ? run : 128;

				put(w, (unsigned char)(256 - take));
				k += take;
				run -= take;
			}
			continue;
		}
		for (run = 0; k + run <= last && ega(p, w0 + k + run) && run < 127; run++)
			;
		put(w, (unsigned char)run);
		for (j = 0; j < run; j++)
			put(w, spix(p, w0 + k + j));
		k += run;
	}
	put(w, 0);
}

typedef struct { long h, w, x, y, at; } frame;

/* The frames of a block: their geometry and where their pixels are. */
static int frames(const unsigned char *b, long len, frame *f, int max)
{
	long p = 1;
	int  k, n;

	if (len >= 17) {                        /* one plain frame: a big picture */
		long h = b[0] | b[1] << 8, w8 = b[2] | b[3] << 8;

		if (b[8] == 1 && h && w8 && len == 17 + h * w8 * 4) {
			f[0].h = h;
			f[0].w = 8 * w8;
			f[0].x = b[4] | b[5] << 8;
			f[0].y = b[6] | b[7] << 8;
			f[0].at = 17;
			return 1;
		}
	}
	if (len < 1)
		return GBDA_EFRAME;
	n = b[0];
	for (k = 0; k < n; k++) {
		long h, w;

		if (k >= max || p + 21 > len)
			return GBDA_EFRAME;
		h = b[p + 4] | b[p + 5] << 8;
		w = 8L * (b[p + 6] | b[p + 7] << 8);
		if (b[p + 12] != 1 || !h || !w || p + 21 + h * w / 2 > len)
			return GBDA_EFRAME;
		f[k].h = h;
		f[k].w = w;
		f[k].x = b[p + 8] | b[p + 9] << 8;
		f[k].y = b[p + 10] | b[p + 11] << 8;
		f[k].at = p + 21;
		p += 21 + h * w / 2;
	}
	return p == len ? n : GBDA_EFRAME;
}

static void rows(wbuf *w, const unsigned char *block, const frame *f,
                 const frame *f0, int sprite)
{
	long y;

	g_xor = NULL;
	if (!sprite && f != f0) {
		g_xor = block + f0->at;
		g_xorn = f->h * f->w / 2 < f0->h * f0->w / 2 ? f->h * f->w / 2
		                                             : f0->h * f0->w / 2;
	}

	for (y = 0; y < f->h; y++)
		if (sprite)
			m23row(w, block + f->at, y * f->w, f->w);
		else
			packrow(w, block + f->at, y * f->w, f->w);
	g_xor = NULL;
}

static long build(const unsigned char *block, long len,
                  unsigned char *out, long max, int sprite)
{
	frame    f[64];
	long     size[65], k, off;
	int      n = frames(block, len, f, 64), i;
	wbuf     w;

	if (n < 0)
		return n;
	/* the entries' sizes: the palette, then each frame measured */
	size[0] = 8 + 48;
	for (i = 0; i < n; i++) {
		w.out = NULL, w.max = 0, w.n = 0;
		rows(&w, block, &f[i], &f[0], sprite);
		size[i + 1] = 8 + w.n + (w.n & 1);
	}
	w.out = out, w.max = max, w.n = 0;
	put(&w, 'G'); put(&w, 'L'); put(&w, 'I'); put(&w, 'B');
	off = GBDA_HDR + 4L * (n + 2);
	for (k = 0; k <= n; k++)
		off += size[k];
	put32(&w, (unsigned long)off);
	put16(&w, (unsigned)(n + 1));
	put(&w, 0);
	put(&w, 0);
	put(&w, 'T'); put(&w, 'I'); put(&w, 'L'); put(&w, 'E');
	off = GBDA_HDR + 4L * (n + 2);
	for (k = 0; k <= n; k++) {
		put32(&w, (unsigned long)off);
		off += size[k];
	}
	put32(&w, (unsigned long)off);
	put16(&w, 5);                           /* the palette */
	put16(&w, sprite ? SBASE : BASE);
	put16(&w, 16);
	put(&w, 0);
	put(&w, 0xc8);
	for (k = 0; k < 16; k++) {
		put(&w, k_ega[k][0]);
		put(&w, k_ega[k][1]);
		put(&w, k_ega[k][2]);
	}
	for (i = 0; i < n; i++) {               /* the frames */
		long start;

		put16(&w, (unsigned)f[i].h);
		put16(&w, sprite ? (unsigned)(-8 * f[i].y) & 0xffffu : 0);
		put16(&w, sprite ? (unsigned)(-8 * f[i].x) & 0xffffu : 0);
		put(&w, (unsigned char)(f[i].w / 8));
		put(&w, sprite ? 0xc7 : 0xc2);
		start = w.n;
		rows(&w, block, &f[i], &f[0], sprite);
		if ((w.n - start) & 1)
			put(&w, 0);
	}
	if (out != NULL && w.n > max)
		return GBDA_EROOM;
	return w.n;
}

long gbda_picture(const unsigned char *block, long len,
                  unsigned char *out, long max)
{
	return build(block, len, out, max, 0);
}

long gbda_sprite(const unsigned char *block, long len,
                 unsigned char *out, long max)
{
	return build(block, len, out, max, 1);
}

long gbda_head(const unsigned *id, const long *size, unsigned n, unsigned shift,
               unsigned char *out)
{
	wbuf     w;
	long     off, tab = 2 + 4L * n;
	unsigned k;

	w.out = out, w.max = 0x7fffffffL, w.n = 0;
	put(&w, 'G'); put(&w, 'L'); put(&w, 'I'); put(&w, 'B');
	off = GBDA_HDR + 4L * (n + 2) + tab;
	for (k = 0; k < n; k++)
		off += size[k];
	put32(&w, (unsigned long)off);
	put16(&w, n + 1);
	put(&w, 0);
	put(&w, 1);                             /* an id table */
	put(&w, 'G'); put(&w, 'L'); put(&w, 'I'); put(&w, 'B');
	off = GBDA_HDR + 4L * (n + 2);
	put32(&w, (unsigned long)off);
	off += tab;
	for (k = 0; k < n; k++) {
		put32(&w, (unsigned long)off);
		off += size[k];
	}
	put32(&w, (unsigned long)off);
	put16(&w, n);
	for (k = 0; k < n; k++) {
		put16(&w, id[k] + shift);
		put16(&w, k + 1);
	}
	return w.n;
}

/* gbdaxart.icon_entry: one CPIC block as a raw type-5 frame, 255 where
 * the game masks colour 0, 144 + index elsewhere: a fight's colours are
 * its floor set's (FRUA never installs the icon library's palette), and
 * the games' floors (gbda_combat) hold the EGA colours at 144..159. */
#define IBASE  CBASE
#define ICLEAR 255

long gbda_icon(const unsigned char *block, long len,
               unsigned char *out, long max)
{
	unsigned h, w8;
	long     n, i;
	wbuf     w;

	if (block == NULL || len < 17)
		return GBDA_EFRAME;
	h = block[0] | (unsigned)block[1] << 8;
	w8 = block[2] | (unsigned)block[3] << 8;
	n = (long)h * w8 * 4;
	if (block[8] != 1 || h == 0 || w8 == 0 || w8 > 255 || len != 17 + n)
		return GBDA_EFRAME;
	if (out == NULL)
		return 8 + 2 * n;
	if (8 + 2 * n > max)
		return GBDA_EROOM;
	w.out = out, w.max = max, w.n = 0;
	put16(&w, h);
	put16(&w, 0);
	put16(&w, 0);
	put(&w, (unsigned char)w8);
	put(&w, 0xc5);
	for (i = 0; i < n; i++) {
		unsigned char b = block[17 + i];

		put(&w, (b >> 4) ? (unsigned char)(IBASE + (b >> 4)) : ICLEAR);
		put(&w, (b & 15) ? (unsigned char)(IBASE + (b & 15)) : ICLEAR);
	}
	return w.n;
}

/* gbdaxart.icon_library's head: the flat TILE GLIB's header and offsets,
 * entry 0 the id table (id[k] against entry k + 2), entry 1 the palette
 * (the EGA colours at CLUT 144..159). The icons follow in order. */
long gbda_icon_head(const unsigned *id, const long *size, unsigned n,
                    unsigned char *out)
{
	wbuf     w;
	long     off, tab = 2 + 4L * n, pal = 8 + 48;
	unsigned k;

	w.out = out, w.max = 0x7fffffffL, w.n = 0;
	put(&w, 'G'); put(&w, 'L'); put(&w, 'I'); put(&w, 'B');
	off = GBDA_HDR + 4L * (n + 3) + tab + pal;
	for (k = 0; k < n; k++)
		off += size[k];
	put32(&w, (unsigned long)off);
	put16(&w, n + 2);
	put(&w, 0);
	put(&w, 1);                             /* an id table */
	put(&w, 'T'); put(&w, 'I'); put(&w, 'L'); put(&w, 'E');
	off = GBDA_HDR + 4L * (n + 3);
	put32(&w, (unsigned long)off);
	off += tab;
	put32(&w, (unsigned long)off);
	off += pal;
	for (k = 0; k < n; k++) {
		put32(&w, (unsigned long)off);
		off += size[k];
	}
	put32(&w, (unsigned long)off);
	put16(&w, n);
	for (k = 0; k < n; k++) {
		put16(&w, id[k]);
		put16(&w, k + 2);
	}
	put16(&w, 5);                           /* the palette */
	put16(&w, IBASE);
	put16(&w, 16);
	put(&w, 0);
	put(&w, 0xc8);
	for (k = 0; k < 16; k++) {
		put(&w, k_ega[k][0]);
		put(&w, k_ega[k][1]);
		put(&w, k_ega[k][2]);
	}
	return w.n;
}

static unsigned long be32(const unsigned char *p)
{
	return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16
	     | (unsigned long)p[2] << 8 | p[3];
}

#define TILE 24

/* gbdaxart.COK_WILD / COK_RAND: Champions' wilderness floor, WILDCOM's
 * tiles 0..33 as they are, then RANDCOM's six at 34..39 (GAME.OVR 0xf1c3
 * loads them there); -1 keeps FRUA's. */
const signed char gbda_cok_wild[GBDA_COK_WILD_N] = {
	0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
	18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33,
	-1, -1, -1, -1, -1, -1
};
const signed char gbda_cok_rand[GBDA_COK_WILD_N] = {
	-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 1, 2, 3, 4, 5
};

/* gbdaxart.FURNITURE / GRASS / FLOOR */
#define DKK_TABLE 38
#define DKK_CHAIR 39
#define DKK_GRASS 37
#define DKK_FLOOR 22

long gbda_dkk_furniture(unsigned char *glib, long len)
{
	static const unsigned char tiles[4] = { DKK_TABLE, DKK_CHAIR, DKK_GRASS, DKK_FLOOR };
	unsigned long off[DKK_CHAIR + 2];
	unsigned      cnt, k;
	long          i;

	if (len < GBDA_HDR || memcmp(glib, "GLIB", 4) != 0)
		return GBDA_EFRAME;
	cnt = (unsigned)glib[8] << 8 | glib[9];
	if (cnt < DKK_CHAIR + 2 || GBDA_HDR + 4L * (DKK_CHAIR + 2) > len)
		return GBDA_EFRAME;
	for (k = 0; k < DKK_CHAIR + 2; k++) {
		off[k] = be32(glib + GBDA_HDR + 4 * k);
		if (off[k] > (unsigned long)len || (k && off[k] < off[k - 1]))
			return GBDA_EFRAME;
	}
	for (k = 0; k < 4; k++) {
		unsigned long e = off[tiles[k] + 1];

		if (off[tiles[k] + 2] < e + 8 + TILE * TILE
		 || ((unsigned)glib[e] << 8 | glib[e + 1]) != TILE
		 || glib[e + 6] != TILE / 8 || (glib[e + 7] & 15) != 0)
			return GBDA_EFRAME;
	}
	for (k = 0; k < 2; k++) {
		unsigned char       *t = glib + off[tiles[k] + 1] + 8;
		const unsigned char *g = glib + off[DKK_GRASS + 1] + 8;
		const unsigned char *f = glib + off[DKK_FLOOR + 1] + 8;

		for (i = 0; i < TILE * TILE; i++)
			if (t[i] == g[i])
				t[i] = f[i];
	}
	return len;
}

long gbda_combat(const unsigned char *block, long len,
                 const unsigned char *tmpl, long tlen,
                 const signed char *order, unsigned norder,
                 unsigned char *out, long max)
{
	unsigned long off[256];
	unsigned      n, cnt, k, start, ncol, v, used;
	long          i, pal;

	if (block == NULL || len < 17 || (block[0] | block[1] << 8) != TILE
	 || (block[2] | block[3] << 8) != TILE / 8)
		return GBDA_EFRAME;
	n = block[8];
	if (len != 17 + (long)n * TILE * TILE / 2)
		return GBDA_EFRAME;
	used = order ? norder : n;
	for (k = 0; order && k < norder; k++)
		if (order[k] >= (int)n)
			return GBDA_EFRAME;
	if (tlen < GBDA_HDR || memcmp(tmpl, "GLIB", 4) != 0)
		return GBDA_EFRAME;
	cnt = (unsigned)tmpl[8] << 8 | tmpl[9];
	if (cnt < used + 1 || cnt > 255 || GBDA_HDR + 4L * (long)(cnt + 1) > tlen)
		return GBDA_EFRAME;
	for (k = 0; k <= cnt; k++) {
		off[k] = be32(tmpl + GBDA_HDR + 4 * k);
		if (off[k] > (unsigned long)tlen || (k && off[k] < off[k - 1]))
			return GBDA_EFRAME;
	}
	if (max < tlen)
		return GBDA_EROOM;
	pal = (long)off[0];
	if (off[1] < off[0] + 8)
		return GBDA_EFRAME;
	start = (unsigned)tmpl[pal + 2] << 8 | tmpl[pal + 3];
	ncol = (unsigned)tmpl[pal + 4] << 8 | tmpl[pal + 5];
	if ((tmpl[pal + 7] & 15) != 8 || start > CBASE || start + ncol < CBASE + 16
	 || off[0] + 8 + 3UL * ncol > off[1])
		return GBDA_EFRAME;
	memcpy(out, tmpl, (size_t)tlen);
	for (v = 0; v < 16; v++)
		memcpy(out + pal + 8 + 3 * (CBASE + v - start), k_ega[v], 3);
	for (k = 0; k < used; k++) {
		unsigned long e = off[k + 1];
		long          j = order ? order[k] : (long)k;
		const unsigned char *src = block + 17 + j * TILE * TILE / 2;

		if (j < 0)
			continue;
		if (off[k + 2] < e + 8 + TILE * TILE
		 || ((unsigned)tmpl[e] << 8 | tmpl[e + 1]) != TILE
		 || tmpl[e + 6] != TILE / 8 || (tmpl[e + 7] & 15) != 0)
			return GBDA_EFRAME;
		for (i = 0; i < TILE * TILE; i++)
			out[e + 8 + i] = (unsigned char)(CBASE
			    + ((i & 1) ? (src[i >> 1] & 15) : (src[i >> 1] >> 4)));
	}
	return tlen;
}
