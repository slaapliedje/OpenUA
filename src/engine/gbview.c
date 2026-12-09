/*
 * gbview.c — Champions' and Death Knights' 3D view as the games draw it. See
 * gbview.h; tools/gbdaxwall.py is the reference, COAB (ovr031.cs
 * Draw3dWorld, ovr038.cs Put8x8Symbol, GeoBlock.cs WallDefs) the source.
 */
#include <string.h>

#include <stdlib.h>

#include "gbview.h"

static const unsigned short k_fix[5] = { 0x01, 0x2E, 0x74, 0xBA, 0x100 };
static const unsigned char k_idx[10]  = { 0, 2, 6, 10, 22, 38, 54, 110, 132, 154 };
static const unsigned char k_cols[10] = { 1, 1, 1, 3, 2, 2, 7, 2, 2, 1 };
static const unsigned char k_rows[10] = { 2, 4, 4, 4, 8, 8, 8, 11, 11, 2 };
/* Column_A..J and Row_A..J */
enum { CA = 5, CB = 4, CC = 6, CD = 4, CE = 2, CF = 7, CG = 2, CH = 0, CI = 9, CJ = 5 };
enum { RA = 4, RB = 3, RC = 3, RD = 3, RE = 1, RF = 1, RG = 1, RH = 0, RI = 0, RJ = 4 };
static const signed char k_dx[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
static const signed char k_dy[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
static const unsigned char k_sky[16] = {
	0x00, 0x0F, 0x04, 0x0B, 0x0D, 0x02, 0x09, 0x0E,
	0x00, 0x0F, 0x04, 0x0B, 0x0D, 0x02, 0x09, 0x0E
};

static unsigned u16(const unsigned char *p)
{
	return (unsigned)p[0] | (unsigned)p[1] << 8;
}

int gbv1_sky_colour(unsigned v)
{
	return k_sky[v & 15];
}

int gbv1_tiles(const unsigned char *blk, long len, unsigned char *out, int max)
{
	int n, i, k;

	if (len < 17 || u16(blk) != 8 || u16(blk + 2) != 1)
		return -1;
	n = blk[8];
	if (n == 0xff && len == 17 + 32L * 256)
		n = 256;                        /* Death Knights' wall blocks */
	if (len != 17 + 32L * n || n > max)
		return -1;
	for (i = 0; i < n * 32; i++) {
		unsigned b = blk[17 + i];

		for (k = 0; k < 2; k++) {
			unsigned c = k ? (b & 15) : (b >> 4);

			out[2 * i + k] = (unsigned char)(c == 13 ? GBV1_CLEAR : c);
		}
	}
	return n;
}

int gbv1_picture(const unsigned char *blk, long len, gbv1_pic *p)
{
	unsigned h, w8;
	long i, n;

	p->h = 0;
	if (len < 17)
		return -1;
	h = u16(blk);
	w8 = u16(blk + 2);
	n = (long)h * w8 * 4;
	if (h == 0 || w8 == 0 || (long)h * w8 * 8 > (long)sizeof p->px
	 || len < 17 + n)
		return -1;
	for (i = 0; i < n; i++) {
		p->px[2 * i] = (unsigned char)(blk[17 + i] >> 4);
		p->px[2 * i + 1] = (unsigned char)(blk[17 + i] & 15);
	}
	p->h = (short)h;
	p->w = (short)(8 * w8);
	return 0;
}

int gbv1_walldef(gbv1_art *a, int set, const unsigned char *defs, long len)
{
	int count, b, t, i;
	unsigned shift;

	if (set < 1 || set > 3 || len <= 0 || len % 780)
		return -1;
	count = (int)(len / 780);
	if (count + set > 4)
		return -1;
	shift = k_fix[set] - k_fix[1];          /* WallDefBlock.Offset */
	for (b = 0; b < count; b++)
		for (t = 0; t < 5; t++)
			for (i = 0; i < 156; i++) {
				unsigned v = defs[b * 780L + t * 156 + i];

				a->def[set + b - 1][t][i] =
				    (unsigned char)(v >= 0x2D ? v + shift : v);
			}
	for (b = 0; b < count; b++)
		a->have[set + b - 1] = 1;
	return count;
}

int gbv1_walldef_dkk(gbv1_art *a, const unsigned char *defs, long len)
{
	int count, b, t, i;

	if (len <= 0 || len % 780 || len / 780 > 3)
		return -1;
	count = (int)(len / 780);
	for (b = 0; b < count; b++) {
		for (t = 0; t < 5; t++)
			for (i = 0; i < 156; i++)
				a->def[b][t][i] = defs[b * 780L + t * 156 + i];
		a->have[b] = 1;
	}
	a->dkk = 1;
	return count;
}

void gbv1_release(gbv1_art *a)
{
	int s;

	for (s = 0; s < 5; s++) {
		free(a->tile[s]);
		a->tile[s] = NULL;
		a->ntile[s] = 0;
	}
}

int gbv1_symbols(gbv1_art *a, int s, const unsigned char *blk, long len)
{
	int n;

	if (s < 0 || s > 4)
		return -1;
	free(a->tile[s]);
	a->tile[s] = NULL;
	a->ntile[s] = 0;
	if (len < 17)
		return -1;
	n = blk[8] == 0xff ? 256 : blk[8];  /* gbv1_tiles checks the rest */
	if (n == 0 || n > GBV1_TILES)
		return -1;
	a->tile[s] = (unsigned char *)malloc((size_t)n * 64);
	if (a->tile[s] == NULL)
		return -1;
	n = gbv1_tiles(blk, len, a->tile[s], n);
	if (n < 0) {
		free(a->tile[s]);
		a->tile[s] = NULL;
		return -1;
	}
	a->ntile[s] = (unsigned short)n;
	return 0;
}

typedef struct {
	const gbv1_art *a;
	gbv1_wall_fn    wall;
	void           *ctx;
	unsigned char  *out;
} view;

/* Put8x8Symbol: the tile's set is its id's range */
static void put(view *v, unsigned id, int row, int col)
{
	const unsigned char *t;
	int ss = 0, yy, xx;

	if (row < 0 || row > 10 || col < 0 || col > 10 || id == 0)
		return;
	if (v->a->dkk) {                    /* GAME.OVR 0x3d912 */
		ss = id <= 255 ? 0 : 4;
		id -= ss ? 256 : 0;
	} else {
		while (ss < 4 && id >= k_fix[ss + 1])
			ss++;
		id -= k_fix[ss];
	}
	if (id >= v->a->ntile[ss])
		return;
	t = v->a->tile[ss] + id * 64;
	for (yy = 0; yy < 8; yy++) {
		unsigned char *o = v->out + (long)(row * 8 + yy) * GBV1_SIDE + col * 8;

		for (xx = 0; xx < 8; xx++)
			if (t[yy * 8 + xx] != GBV1_CLEAR)
				o[xx] = t[yy * 8 + xx];
	}
}

/* draw_3D_8x8_titles */
static void titles(view *v, int off, unsigned slot, int row0, int col0)
{
	int i, ws, typ, r, c;

	if (slot == 0)
		return;
	ws = (int)(slot - 1) / 5;
	typ = (int)(slot - 1) % 5;
	if (!v->a->have[ws])
		return;
	i = k_idx[off];
	for (r = row0; r < row0 + k_rows[off]; r++)
		for (c = col0; c < col0 + k_cols[off]; c++)
			put(v, v->a->def[ws][typ][i++], r, c);
}

static unsigned wall(view *v, int d, int y, int x)
{
	return v->wall(v->ctx, x, y, d);
}

static void far(view *v, int d, int left, int right, int x0, int y0)
{
	int pass, k;

	for (pass = 0; pass < 2; pass++) {
		int side = pass ? right : left, sgn = pass ? 1 : -1;
		int x = x0, y = y0, col = 0;
		unsigned last = 0;

		for (k = 0; k < 4; k++) {
			unsigned w = wall(v, d, y, x);

			if (w) {
				if (last)
					titles(v, 9, last, RJ, CJ + col - sgn);
				last = w;
				titles(v, 0, w, RA, CA + col);
			} else {
				if (last && wall(v, side, y - k_dy[side], x - k_dx[side]))
					titles(v, 9, last, RJ, CJ + col - sgn);
				last = 0;
			}
			col += 2 * sgn;
			x += k_dx[side];
			y += k_dy[side];
		}
	}
	for (pass = 0; pass < 2; pass++) {
		int side = pass ? right : left, sgn = pass ? 1 : -1;
		int off = pass ? 2 : 1, row = pass ? RC : RB, c0 = pass ? CC : CB;
		int x = x0, y = y0, col = 0;

		for (k = 0; k < 3; k++) {
			unsigned w = wall(v, side, y, x);

			if (w)
				titles(v, off, w, row, c0 + col + (k == 0 ? 0 : sgn));
			col += 2 * sgn;
			x += k_dx[side];
			y += k_dy[side];
		}
	}
}

static void mid(view *v, int d, int left, int right, int x0, int y0)
{
	int x = x0 + 2 * k_dx[left], y = y0 + 2 * k_dy[left], c = -6, k;

	for (k = 0; k < 3; k++) {
		titles(v, 3, wall(v, d, y, x), RD, CD + c);
		titles(v, 4, wall(v, left, y, x), RE, CE + c);
		c += 3;
		x += k_dx[right];
		y += k_dy[right];
	}
	x = x0 + 2 * k_dx[right];
	y = y0 + 2 * k_dy[right];
	c = 6;
	for (k = 0; k < 3; k++) {
		titles(v, 3, wall(v, d, y, x), RD, CD + c);
		titles(v, 5, wall(v, right, y, x), RF, CF + c);
		c -= 3;
		x += k_dx[left];
		y += k_dy[left];
	}
}

static void near(view *v, int d, int left, int right, int x0, int y0)
{
	int x = x0 + k_dx[left], y = y0 + k_dy[left], c = -7, k;

	for (k = 0; k < 2; k++) {
		titles(v, 6, wall(v, d, y, x), RG, CG + c);
		titles(v, 7, wall(v, left, y, x), RH, CH + c);
		c += 7;
		x += k_dx[right];
		y += k_dy[right];
	}
	x = x0 + k_dx[right];
	y = y0 + k_dy[right];
	c = 7;
	for (k = 0; k < 2; k++) {
		titles(v, 6, wall(v, d, y, x), RG, CG + c);
		titles(v, 8, wall(v, right, y, x), RI, CI + c);
		c -= 7;
		x += k_dx[left];
		y += k_dy[left];
	}
}

/* OverlayBounded: a picture at grid (row, col) of the window, colour
 * `clear` transparent (-1: none) */
static void overlay(view *v, const gbv1_pic *p, int row, int col, int clear)
{
	int yy, xx;

	if (p->h == 0)
		return;
	for (yy = 0; yy < p->h; yy++) {
		int y = row * 8 + yy;

		if (y < 0 || y >= GBV1_SIDE)
			continue;
		for (xx = 0; xx < p->w; xx++) {
			int x = col * 8 + xx;
			unsigned char c = p->px[yy * p->w + xx];

			if (c != clear && x >= 0 && x < GBV1_SIDE)
				v->out[y * GBV1_SIDE + x] = c;
		}
	}
}

void gbv1_draw(const gbv1_art *a, gbv1_wall_fn wf, void *ctx,
               int x, int y, int d, int sky, int outdoor, int hour,
               unsigned char *out)
{
	view v;
	int left = (d + 6) & 7, right = (d + 2) & 7, behind = (d + 4) & 7;
	int px = x + 2 * k_dx[d], py = y + 2 * k_dy[d], step;

	v.a = a;
	v.wall = wf;
	v.ctx = ctx;
	v.out = out;
	/* Draw3dWorldBackground: sky, two black lines, ground (8) */
	memset(out, sky, 44 * GBV1_SIDE);
	memset(out + 44 * GBV1_SIDE, 0, 2 * GBV1_SIDE);
	memset(out + 46 * GBV1_SIDE, 8, 42 * GBV1_SIDE);
	if (!a->dkk && outdoor && sky == 11) {
		const gbv1_pic *sun = &a->sky[1];

		if (hour >= 1 && hour <= 5) {
			if (d == 2)
				overlay(&v, sun, 5 - hour, 7, 13);
			else if (d == 4 && hour > 2)
				overlay(&v, sun, 5 - hour, hour - 3, 13);
		} else if (hour >= 13 && hour <= 18) {
			if (d == 6)
				overlay(&v, sun, hour - 13, 0, 13);
			else if (d == 4 && hour >= 16)
				overlay(&v, sun, hour - 13, hour - 8, 13);
		}
		if (d == 0)
			overlay(&v, &a->sky[0], 0, 0, 13);
	}
	if (a->dkk) {
		/* GAME.OVR 0x39b01: outdoors SKYGRND 2 over the whole window,
		 * from hour 14 the night sky (1) over its top, both unmasked */
		if (outdoor) {
			overlay(&v, &a->sky[2], 0, 0, -1);
			if (hour >= 14)
				overlay(&v, &a->sky[1], 0, 0, -1);
		}
	} else {
		overlay(&v, &a->sky[2], 5, 0, 13);
	}
	for (step = 2; step >= 0; step--) {
		if (step == 2)
			far(&v, d, left, right, px, py);
		else if (step == 1)
			mid(&v, d, left, right, px, py);
		else
			near(&v, d, left, right, px, py);
		px += k_dx[behind];
		py += k_dy[behind];
	}
}
