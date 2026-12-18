/*
 * gbdaa.c — the Amiga Gold Box art (.DAA) as GLIB picture libraries. See
 * gbdaa.h; tools/gbdaa.py and tools/gbdaaart.py are the reference,
 * tests/test_gbdaa_c.py holds them together byte for byte.
 */
#include <string.h>

#include "gbdaa.h"

#define PBASE  32               /* gbdaaart.PIC_BASE    */
#define SBASE 176               /* gbdaaart.SPRITE_BASE */
#define MAXW 1024               /* the widest row read  */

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
