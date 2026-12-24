/*
 * gbdaa.c — the Amiga Gold Box art (.DAA) as GLIB picture libraries. See
 * gbdaa.h; tools/gbdaa.py and tools/gbdaaart.py are the reference,
 * tests/test_gbdaa_c.py holds them together byte for byte.
 */
#include <string.h>

#include "gbdaa.h"

#define PBASE  32               /* gbdaaart.PIC_BASE    */
#define SBASE 176               /* gbdaaart.SPRITE_BASE */
#define MAXW 2048               /* the widest row read: Death Knights' 45 floor tiles are 1080 */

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

static unsigned be16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }

long gbdaa_base(const unsigned char *head)
{
	return (long)be16(head);
}

int gbdaa_table(const unsigned char *head, long hlen, long flen,
                gbdaa_ent *e, int max)
{
	long base, sum = 0, i, n;

	if (hlen < 2 || flen < 2)
		return GBDAA_EFORMAT;
	base = gbdaa_base(head);
	if (base < 2 || base > flen || base > hlen)
		return GBDAA_EFORMAT;
	if ((base - 2) % 9 == 0) {              /* id, offset 4, raw 2, packed 2 */
		n = (base - 2) / 9;
		for (i = 0; i < n; i++)
			sum += be16(head + 2 + 9 * i + 7);
		if (sum == flen - base) {
			if (n > max)
				return GBDAA_EFORMAT;
			for (i = 0; i < n; i++) {
				const unsigned char *t = head + 2 + 9 * i;

				e[i].id = t[0];
				e[i].dos = 1;
				e[i].off = base + (long)((unsigned long)t[1] << 24
				         | (unsigned long)t[2] << 16 | (unsigned long)t[3] << 8 | t[4]);
				e[i].raw = (long)be16(t + 5);
				e[i].plen = (long)be16(t + 7);
				if (e[i].off + e[i].plen > flen)
					return GBDAA_EFORMAT;
			}
			return (int)n;
		}
	}
	if ((base - 2) % 6)
		return GBDAA_EFORMAT;
	n = (base - 2) / 6;                     /* id, offset 5: runs to the next */
	if (n > max)
		return GBDAA_EFORMAT;
	for (i = 0; i < n; i++) {
		const unsigned char *t = head + 2 + 6 * i;

		e[i].id = t[0];
		e[i].dos = 0;
		e[i].raw = 0;
		/* offsets past 2^31 are no archive here */
		if (t[1])
			return GBDAA_EFORMAT;
		e[i].off = (long)((unsigned long)t[2] << 24 | (unsigned long)t[3] << 16
		         | (unsigned long)t[4] << 8 | t[5]);
	}
	for (i = 0; i < n; i++) {
		long end = flen - base, k;

		if (e[i].off >= end)
			return GBDAA_EFORMAT;
		for (k = 0; k < n; k++)
			if (e[k].off > e[i].off && e[k].off < end)
				end = e[k].off;
		e[i].plen = end - e[i].off;
	}
	for (i = 0; i < n; i++)
		e[i].off += base;
	return (int)n;
}

long gbdaa_unpack(const gbdaa_ent *e, const unsigned char *src,
                  unsigned char *out, long max)
{
	long p = 0, n = 0;

	while (p < e->plen) {
		unsigned c = src[p++];

		if (c < 0x80) {
			long k = (long)c + 1;

			if (p + k > e->plen)
				k = e->plen - p;        /* as a slice would */
			if (n + k > max)
				return GBDAA_EROOM;
			memcpy(out + n, src + p, (size_t)k);
			n += k;
			p += k;
		} else if (c > 0x80 || e->dos) {
			long k = (e->dos ? 256 : 257) - (long)c;

			if (p >= e->plen)
				break;              /* a run with no byte: nothing */
			if (n + k > max)
				return GBDAA_EROOM;
			memset(out + n, src[p], (size_t)k);
			n += k;
			p++;
		}
	}
	if (e->dos && n != e->raw)
		return GBDAA_EFORMAT;
	return n;
}

/* One row of pixels, five (or `np`) planes one after another, each `h`
 * rows of `stride` bytes; the row's `w` pixels from byte x0. */
static void plrow(const unsigned char *d, long h, long stride, int np,
                  long y, long x0, long w, unsigned char *row)
{
	long x;

	for (x = 0; x < w; x++) {
		long          at = x0 + (x >> 3);
		int           bit = 7 - (int)(x & 7), p;
		unsigned char c = 0;

		for (p = 0; p < np; p++)
			if (d[(p * h + y) * stride + at] >> bit & 1)
				c |= (unsigned char)(1 << p);
		row[x] = c;
	}
}

/* art_convert.packbits_row: runs of 3+ break a literal, a run of 2 only
 * when no literal is open, literals cap at 128 */
static void lit(wbuf *w, const unsigned char *r, long j, long i)
{
	long k;

	for (; i - j > 128; j += 128) {
		put(w, 127);
		for (k = 0; k < 128; k++)
			put(w, r[j + k]);
	}
	if (i > j) {
		put(w, (unsigned char)(i - j - 1));
		for (k = j; k < i; k++)
			put(w, r[k]);
	}
}

static void packrow(wbuf *w, const unsigned char *r, long n)
{
	long i = 0, ls = -1;

	while (i < n) {
		long run = 1;

		while (i + run < n && r[i + run] == r[i] && run < 128)
			run++;
		if (run >= 3 || (run == 2 && ls < 0)) {
			if (ls >= 0)
				lit(w, r, ls, i);
			ls = -1;
			put(w, (unsigned char)(257 - run));
			put(w, r[i]);
			i += run;
		} else {
			if (ls < 0)
				ls = i;
			i++;
			if (i - ls == 128) {
				lit(w, r, ls, i);
				ls = -1;
			}
		}
	}
	if (ls >= 0)
		lit(w, r, ls, n);
}

/* art_convert.m23_encode, the linear layout, one row; `r` holds the
 * Amiga indices and `clear` is the see-through one */
static void m23row(wbuf *w, const unsigned char *r, long n, unsigned clear)
{
	long k = 0, last = -1, run, j;

	for (j = 0; j < n; j++)
		if (r[j] != clear)
			last = j;
	while (k <= last) {
		if (r[k] == clear) {
			for (run = 0; k + run <= last && r[k + run] == clear; run++)
				;
			while (run) {
				long take = run < 128 ? run : 128;

				put(w, (unsigned char)(256 - take));
				k += take;
				run -= take;
			}
			continue;
		}
		for (run = 0; k + run <= last && r[k + run] != clear && run < 127; run++)
			;
		put(w, (unsigned char)run);
		for (j = 0; j < run; j++)
			put(w, (unsigned char)(SBASE + r[k + j]));
		k += run;
	}
	put(w, 0);
}

static void palette(wbuf *w, const unsigned char *cols, unsigned base)
{
	int k;

	put16(w, 5);
	put16(w, base);
	put16(w, 32);
	put(w, 0);
	put(w, 0xc8);
	for (k = 0; k < 32; k++) {
		unsigned c = be16(cols + 2 * k);

		put(w, (unsigned char)((c >> 8 & 15) * 17));
		put(w, (unsigned char)((c >> 4 & 15) * 17));
		put(w, (unsigned char)((c & 15) * 17));
	}
}

typedef struct {
	const unsigned char *d;     /* the planes            */
	const unsigned char *x;     /* XORed with these, or NULL */
	long h, w8, stride, x0;
	int  np;
} plane_src;

/* A frame entry: method 18 (type 2), or a sprite's method 23 (type 7). */
static void frame(wbuf *w, const plane_src *s, int sprite, long sx, long sy,
                  unsigned clear)
{
	static unsigned char row[MAXW], xr[MAXW];
	long y, start, k, wpx = 8 * s->w8;

	put16(w, (unsigned)s->h);
	put16(w, sprite ? (unsigned)(-8 * sy) & 0xffffu : 0);
	put16(w, sprite ? (unsigned)(-8 * sx) & 0xffffu : 0);
	put(w, (unsigned char)s->w8);
	put(w, sprite ? 0xc7 : 0xc2);
	start = w->n;
	for (y = 0; y < s->h; y++) {
		plrow(s->d, s->h, s->stride, s->np, y, s->x0, wpx, row);
		if (s->x != NULL) {     /* XOR is per plane bit, so per index */
			plrow(s->x, s->h, s->stride, s->np, y, s->x0, wpx, xr);
			for (k = 0; k < wpx; k++)
				row[k] ^= xr[k];
		}
		if (sprite)
			m23row(w, row, wpx, clear);
		else {
			for (k = 0; k < wpx; k++)
				row[k] = (unsigned char)(PBASE + row[k]);
			packrow(w, row, wpx);
		}
	}
	if ((w->n - start) & 1)
		put(w, 0);
}

/* The TILE library of `n` entries: two passes, the sizes measured first. */
typedef struct {
	const unsigned char *block, *cols;
	unsigned             base;
	int                  nfr, sprite, head;
	long                 h, w8, stride, size, sx, sy, x0;
	int                  np;
	unsigned             clear;
} pic;

static void entry(wbuf *w, const pic *p, int k)
{
	plane_src s;

	if (k == 0) {
		palette(w, p->cols, p->base);
		return;
	}
	k--;
	s.h = p->h, s.w8 = p->w8, s.stride = p->stride, s.np = p->np, s.x0 = p->x0;
	s.d = p->block + p->head + (long)k * (p->size + 1);
	s.x = (k && !(p->sprite && p->head == 95)) ? p->block + p->head : NULL;
	frame(w, &s, p->sprite, p->sx, p->sy, p->clear);
}

static long tile(const pic *p, unsigned char *out, long max)
{
	wbuf w;
	long size[260], off;
	int  k, n = p->nfr + 1;

	if (n > 260)
		return GBDAA_EFORMAT;
	for (k = 0; k < n; k++) {
		w.out = NULL, w.max = 0, w.n = 0;
		entry(&w, p, k);
		size[k] = w.n;
	}
	w.out = out, w.max = max, w.n = 0;
	put(&w, 'G'); put(&w, 'L'); put(&w, 'I'); put(&w, 'B');
	off = 16 + 4L * (n + 1);
	for (k = 0; k < n; k++)
		off += size[k];
	put32(&w, (unsigned long)off);
	put16(&w, (unsigned)n);
	put(&w, 0);
	put(&w, 0);
	put(&w, 'T'); put(&w, 'I'); put(&w, 'L'); put(&w, 'E');
	off = 16 + 4L * (n + 1);
	for (k = 0; k < n; k++) {
		put32(&w, (unsigned long)off);
		off += size[k];
	}
	put32(&w, (unsigned long)off);
	for (k = 0; k < n; k++)
		entry(&w, p, k);
	if (out != NULL && w.n > max)
		return GBDAA_EROOM;
	return w.n;
}

long gbdaa_picture(const unsigned char *block, long len, int sprite,
                   unsigned char *out, long max)
{
	pic p;

	if (len < 87)
		return GBDAA_EFORMAT;
	p.h = be16(block + 1);
	p.w8 = be16(block + 3);
	p.nfr = block[10];
	p.stride = (p.w8 + 1) & ~1L;
	p.size = 5 * p.h * p.stride;
	p.head = (int)(len - p.nfr * (p.size + 1));
	if (!p.nfr || (p.head != 87 && p.head != 95) || 8 * p.w8 > MAXW)
		return GBDAA_EFORMAT;
	p.block = block;
	p.cols = block + 11;
	p.sprite = sprite;
	p.np = 5;
	p.x0 = 0;
	p.base = sprite ? SBASE : PBASE;
	p.sx = be16(block + 5);
	p.sy = be16(block + 7);
	p.clear = p.head == 95 ? 16 : 13;   /* gbdaaart.sprite_clear */
	return tile(&p, out, max);
}

long gbdaa_bigpicture(const unsigned char *block, long len,
                      unsigned char *out, long max)
{
	pic  p;
	long rest;

	if (len < 9)
		return GBDAA_EFORMAT;
	p.h = be16(block);
	p.w8 = be16(block + 2);
	if (block[8] > 1)
		return GBDAA_EFORMAT;           /* one item only */
	p.stride = (p.w8 + 1) & ~1L;
	rest = len - 9 - 64 - 5 * p.h * p.stride;
	if (rest != 0 && rest != 2)
		return GBDAA_EFORMAT;           /* no colours: not a big picture */
	if (8 * p.w8 > MAXW)
		return GBDAA_EFORMAT;
	/* one "frame" at 73, read as a picture's first */
	p.block = block;
	p.cols = block + 9;
	p.head = 73;
	p.nfr = 1;
	p.size = 5 * p.h * p.stride;
	p.sprite = 0;
	p.np = 5;
	p.x0 = 0;
	p.base = PBASE;
	p.sx = p.sy = 0;
	p.clear = 0;
	return tile(&p, out, max);
}

/* --- fights ------------------------------------------------------------- */

#define CBASE  144              /* gbdaaart.COMBAT_BASE: the EGA half */
#define OBASE  160              /* gbdaaart.OWN_BASE: the own sixteen */
#define TILE    24
#define CLEAR  255              /* gbdaxart.ICON_CLEAR */

static const unsigned char k_ega[16][3] = {
	{ 0, 0, 0 }, { 0, 0, 170 }, { 0, 170, 0 }, { 0, 170, 170 },
	{ 170, 0, 0 }, { 170, 0, 170 }, { 170, 85, 0 }, { 170, 170, 170 },
	{ 85, 85, 85 }, { 85, 85, 255 }, { 85, 255, 85 }, { 85, 255, 255 },
	{ 255, 85, 85 }, { 255, 85, 255 }, { 255, 255, 85 }, { 255, 255, 255 }
};

static void rgb(const unsigned char *cols, int k, unsigned char c[3])
{
	unsigned v = be16(cols + 2 * k);

	c[0] = (unsigned char)((v >> 8 & 15) * 17);
	c[1] = (unsigned char)((v >> 4 & 15) * 17);
	c[2] = (unsigned char)((v & 15) * 17);
}

/* gbdaaart.near_ega: the EGA colour a step or less off on every gun */
static int near_ega(const unsigned char c[3])
{
	int e, g;

	for (e = 0; e < 16; e++) {
		for (g = 0; g < 3; g++) {
			int d = (int)c[g] - (int)k_ega[e][g];

			if (d < -17 || d > 17)
				break;
		}
		if (g == 3)
			return e;
	}
	return -1;
}

int gbdaa_combat_slots(const unsigned char *cols, unsigned char slot[32])
{
	unsigned char own[16][3], c[3];
	char          set[16];
	int           i;

	memset(set, 0, sizeof set);
	for (i = 0; i < 32; i++) {
		int e;

		rgb(cols, i, c);
		e = near_ega(c);
		if (e >= 0) {
			slot[i] = (unsigned char)(CBASE + e);
			continue;
		}
		if (set[i & 15] && memcmp(own[i & 15], c, 3) != 0)
			return GBDAA_EFORMAT;
		set[i & 15] = 1;
		memcpy(own[i & 15], c, 3);
		slot[i] = (unsigned char)(OBASE + (i & 15));
	}
	return 0;
}

/* gbdaa.image over a five-plane block with colours: the items' count,
 * else 0 */
static long image5(const unsigned char *block, long len, long *h, long *w8,
                   long *stride)
{
	long n, rest;

	if (len < 9 + 64)
		return 0;
	*h = be16(block);
	*w8 = be16(block + 2);
	n = block[8] ? block[8] : 1;
	*stride = (n * *w8 + 1) & ~1L;
	rest = len - 9 - 64 - 5 * *h * *stride;
	if ((rest != 0 && rest != 2) || !*h || !*w8 || 8 * n * *w8 > MAXW)
		return 0;
	return n;
}

static unsigned long be32(const unsigned char *p)
{
	return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16
	     | (unsigned long)p[2] << 8 | p[3];
}

long gbdaa_combat(const unsigned char *block, long len,
                  const unsigned char *tmpl, long tlen,
                  const signed char *order, unsigned norder,
                  unsigned char *out, long max)
{
	static unsigned char row[MAXW];
	unsigned long off[256];
	unsigned char slot[32], c[3];
	unsigned      cnt, k, start, ncol, used;
	long          n, h, w8, stride, pal, y, x;
	int           i;

	n = image5(block, len, &h, &w8, &stride);
	if (!n || h != TILE || w8 != TILE / 8
	 || gbdaa_combat_slots(block + 9, slot) != 0)
		return GBDAA_EFORMAT;
	used = order ? norder : (unsigned)n;
	for (k = 0; order && k < norder; k++)
		if (order[k] >= n)
			return GBDAA_EFORMAT;
	if (tlen < 16 || memcmp(tmpl, "GLIB", 4) != 0)
		return GBDAA_EFORMAT;
	cnt = (unsigned)tmpl[8] << 8 | tmpl[9];
	if (cnt < used + 1 || cnt > 255 || 16 + 4L * (long)(cnt + 1) > tlen)
		return GBDAA_EFORMAT;
	for (k = 0; k <= cnt; k++) {
		off[k] = be32(tmpl + 16 + 4 * k);
		if (off[k] > (unsigned long)tlen || (k && off[k] < off[k - 1]))
			return GBDAA_EFORMAT;
	}
	if (max < tlen)
		return GBDAA_EROOM;
	pal = (long)off[0];
	if (off[1] < off[0] + 8)
		return GBDAA_EFORMAT;
	start = (unsigned)tmpl[pal + 2] << 8 | tmpl[pal + 3];
	ncol = (unsigned)tmpl[pal + 4] << 8 | tmpl[pal + 5];
	if ((tmpl[pal + 7] & 15) != 8 || start > CBASE || start + ncol < OBASE + 16
	 || off[0] + 8 + 3UL * ncol > off[1])
		return GBDAA_EFORMAT;
	for (k = 0; k < used; k++) {
		unsigned long e = off[k + 1];

		if (order && order[k] < 0)
			continue;
		if (off[k + 2] < e + 8 + TILE * TILE
		 || ((unsigned)tmpl[e] << 8 | tmpl[e + 1]) != TILE
		 || tmpl[e + 6] != TILE / 8 || (tmpl[e + 7] & 15) != 0)
			return GBDAA_EFORMAT;
	}
	memcpy(out, tmpl, (size_t)tlen);
	for (i = 0; i < 16; i++)
		memcpy(out + pal + 8 + 3 * (CBASE + i - start), k_ega[i], 3);
	for (i = 0; i < 32; i++)
		if (slot[i] >= OBASE) {
			rgb(block + 9, i, c);
			memcpy(out + pal + 8 + 3 * (slot[i] - start), c, 3);
		}
	for (k = 0; k < used; k++) {
		long j = order ? order[k] : (long)k;
		unsigned char *t = out + off[k + 1] + 8;

		if (j < 0)
			continue;
		for (y = 0; y < TILE; y++) {
			plrow(block + 73, h, stride, 5, y, j * w8, TILE, row);
			for (x = 0; x < TILE; x++)
				t[y * TILE + x] = slot[row[x]];
		}
	}
	return tlen;
}

long gbdaa_icon(const unsigned char *block, long len,
                unsigned char *out, long max)
{
	static unsigned char row[MAXW];
	unsigned char slot[32], c[3];
	long          n, h, w8, stride, y, x, size;
	unsigned      clear;

	n = image5(block, len, &h, &w8, &stride);
	if (n != 1 || gbdaa_combat_slots(block + 9, slot) != 0)
		return GBDAA_EFORMAT;
	rgb(block + 9, 1, c);
	clear = near_ega(c) == 1 ? 0 : 16;      /* gbdaaart.icon_clear */
	size = 8 + h * w8 * 8;
	if (out == NULL)
		return size;
	if (max < size)
		return GBDAA_EROOM;
	out[0] = (unsigned char)(h >> 8);
	out[1] = (unsigned char)h;
	memset(out + 2, 0, 4);
	out[6] = (unsigned char)w8;
	out[7] = 0xc5;
	for (y = 0; y < h; y++) {
		plrow(block + 73, h, stride, 5, y, 0, 8 * w8, row);
		for (x = 0; x < 8 * w8; x++)
			out[8 + y * 8 * w8 + x] = row[x] == clear ? CLEAR : slot[row[x]];
	}
	return size;
}
