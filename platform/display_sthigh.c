/*
 * Atari ST High monochrome display backend — 640x400, 1 bit.
 *
 * ST High is the Mac's window size exactly (the Mac renders 640x400 by
 * doubling its 320x200-logical art), and 1-bit is where the planar tax
 * vanishes: 1-bit chunky IS planar. The engine's 320x200 8-bit frame maps to
 * the screen as 2x2 cells, dithered by a 4x4 ordered (Bayer) matrix over the
 * screen pixels, 17 levels: set_palette() gives each palette entry a level
 * (platform/include/monolevel.h: the Mac's B&W chrome for the frame and
 * text entries, a lifted brightness for pictures) and its
 * 2-bit patterns per cell parity and byte position, and present() ORs four
 * of them per screen byte. No quantizer, no palette bands, no raster
 * interrupts; it is the colour game as it plays everywhere else, from DOS
 * data, on SM124-class monitors.
 *
 * This is phase 1 (a luminance rendering of the COLOUR game). Phase 2 — the
 * Mac's real B&W mode, selecting the 1-bit art set the resources ship — is
 * engine-side work tracked in docs/ecs-st-quantizer-plan.md.
 *
 * Row-diff presents as in the ST-low backend (the engine's modal loops full-
 * present every pass; diffing keeps idle passes cheap). plat_cursor_* live
 * with the VIDEL backend (inactive here): software cursor, composited.
 */

#include <mint/osbind.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "display.h"
#include "dbglog.h"
#include "plat_sys.h"          /* plat_stram_alloc: Mxalloc is TOS 2.01+ */
#include "monolevel.h"         /* a palette entry's grey level */

#define EN_W        320                 /* engine surface (colour-dither mode) */
#define EN_H        200
#define HI_W        640                 /* ST high screen           */
#define HI_H        400
#define LINE_BYTES  (HI_W / 8)          /* 80 bytes per screen row  */
#define SCREEN_BYTES ((long)LINE_BYTES * HI_H)   /* 32000            */

/* Engine-B&W mode: the Mac's 1-bit game runs a 480x300 window with its own
 * layout (sized for 512x342 compact Macs; the art is 1:1). The surface is
 * byte-per-pixel (0 = white, nonzero = ink) and present packs it 1:1 into
 * the ST High screen, centred. Toggled by FRUA_BWMODE at build time while
 * the B&W arms are brought up (see docs/ecs-st-quantizer-plan.md phase 2). */
#define BW_W        480
#define BW_H        300
#define BW_OX       ((HI_W - BW_W) / 2)          /* 80  */
#define BW_OY       ((HI_H - BW_H) / 2)          /* 50  */

/* Nonzero when the ST High backend is active — the engine's colour-mode
 * derivation reads it (via the port bootstrap) to take the Mac's B&W arms.
 * DEFINED in compat/quickdraw.c (shared): every machine's engine/compat
 * code reads it, but only this backend sets it — an Amiga (or any
 * machine without a 1-bit backend) links without this file and must
 * still resolve the symbol as a constant 0. */
extern int g_dsp_mono_active;

static unsigned char *s_screen_raw;
static unsigned char *s_screen;
static unsigned char *s_chunky;
static unsigned char *s_shadow;         /* chunky at last convert   */
static dsp_surface_t  s_surface;
static short          s_save_rez = -1;
static void          *s_save_phys, *s_save_log;
static short          s_save_pal[16];   /* the desktop's colour registers */
static short          s_force_full;

#ifndef FRUA_BWMODE
/* Colour-dither mode: a 4x4 ordered dither over the SCREEN pixels, 17
 * levels; each logical pixel is a 2x2 screen cell, so its pattern depends
 * on the parity of its logical x and y. s_pat[yp][r][p][idx] is palette
 * entry idx's 2-bit pattern for screen row r (0, 1) of a logical row of
 * parity yp, already shifted to byte position p (0..3, four logical pixels
 * a screen byte; p's parity is the logical x parity), so the packer ORs
 * four lookups and shifts nothing. A SET bit is black. s_lvl keeps each
 * entry's level so a palette write that changes no level costs nothing. */
static unsigned char s_pat[2][2][4][256];
static unsigned char s_lvl[256];
#endif

#ifdef FRUA_BWMODE
/* Engine-B&W luminance LUT: the surface stays COLOUR-INDEXED (so every
 * colour-arm draw — text bg fills, plates, art — works unchanged) and
 * present maps each index by PALETTE LUMINANCE. Rebuilt by set_palette;
 * the default marks only index 0 (black) until a palette arrives.
 * g_dsp_ink[v] == 1 means v is a DARK palette entry, rendered as mono INK
 * (black); the BRIGHT class renders PAPER (white) — DIRECT luminance,
 * verified against real Mac-mono FRUA (the panels keep the colour game's
 * dark look). EXPORTED: the engine's mono planar-page shim (the jt995
 * codec bracket in boot.c) classifies surface pixels through the SAME
 * table, so the codec's 1-bit view and the present always agree. */
unsigned char g_dsp_ink[256];
#endif

#ifndef FRUA_BWMODE
/* Bayer 4x4 thresholds, [screen y & 3][screen x & 3]: a screen pixel of
 * level L (0..16) is white where L > k_bayer. A SET bit is BLACK: the
 * desktop's colour 0 is white, and the backend keeps its palette (the
 * 2x2 path's "set = white" was inverted: its text came out dark). */
static const unsigned char k_bayer[4][4] = {
	{  0,  8,  2, 10 },
	{ 12,  4, 14,  6 },
	{  3, 11,  1,  9 },
	{ 15,  7, 13,  5 },
};

static void pat_entry(short idx, short lvl)
{
	short yp, r, p;

	s_lvl[idx] = (unsigned char)lvl;
	for (yp = 0; yp < 2; yp++)
		for (r = 0; r < 2; r++) {
			const unsigned char *row = k_bayer[yp * 2 + r];

			for (p = 0; p < 4; p++) {
				short xb = (short)((p & 1) * 2);   /* screen x & 3 of the cell */
				unsigned char v = (unsigned char)(
				    ((lvl > row[xb]) ? 0 : 2) | ((lvl > row[xb + 1]) ? 0 : 1));

				s_pat[yp][r][p][idx] = (unsigned char)(v << (6 - 2 * p));
			}
		}
}
#endif

#ifdef FRUA_BWMODE
#define SURF_W BW_W
#define SURF_H BW_H
#else
#define SURF_W EN_W
#define SURF_H EN_H
#endif

static int sthigh_init(short want_w, short want_h)
{
	(void)want_w; (void)want_h;

	s_screen_raw = (unsigned char *)plat_stram_alloc(SCREEN_BYTES + 256);
	s_chunky     = (unsigned char *)plat_stram_alloc((long)SURF_W * SURF_H);
#ifdef FRUA_BWMODE
	/* #16: the mono shadow holds the last PACKED rows (SURF_W/8 bytes each),
	 * not a chunky copy. The present diffs in packed space (60 B/row) and
	 * folds the pack in, instead of memcmp'ing 480 B of chunky then re-packing
	 * changed rows — ~1.5x less memory traffic on the 8 MHz diff-present
	 * hotspot, byte-identical output. */
	s_shadow     = (unsigned char *)plat_stram_alloc((long)(SURF_W / 8) * SURF_H);
#else
	s_shadow     = (unsigned char *)plat_stram_alloc((long)SURF_W * SURF_H);
#endif
	if (s_screen_raw == NULL || s_chunky == NULL || s_shadow == NULL) {
		dbg_log("sthigh: Mxalloc FAILED");
		if (s_screen_raw) { Mfree(s_screen_raw); s_screen_raw = NULL; }
		if (s_chunky)     { Mfree(s_chunky); s_chunky = NULL; }
		if (s_shadow)     { Mfree(s_shadow); s_shadow = NULL; }
		return 1;
	}
	s_screen = (unsigned char *)
	    (((uintptr_t)s_screen_raw + 255) & ~(uintptr_t)255);
	memset(s_screen, 0, SCREEN_BYTES);      /* white field           */
	memset(s_chunky, 0, (size_t)SURF_W * SURF_H);
#ifdef FRUA_BWMODE
	memset(s_shadow, 0, (size_t)(SURF_W / 8) * SURF_H);
#else
	memset(s_shadow, 0, (size_t)SURF_W * SURF_H);
#endif
	s_force_full = 1;

	s_save_rez  = Getrez();
	s_save_phys = Physbase();
	s_save_log  = Logbase();
	/* Save the desktop's colour registers too — see display_ste.c: restoring the
	 * mode alone hands the desktop back wearing our palette (black icons). Mono
	 * only uses 0 and 15, but save all 16: this backend also runs on a colour
	 * monitor booted into ST High, and the cost is nothing. */
	{
		short i;
		for (i = 0; i < 16; i++)
			s_save_pal[i] = Setcolor(i, COL_INQUIRE);
	}
	/* Keep the mono rez the machine booted in; move only the base (the
	 * LOGICAL base stays on the old screen so console prints don't
	 * scribble the display, as in the other Atari backends). */
	Setscreen(s_save_log, s_screen, -1);
	dbg_log_screen_owned();   /* see the videl backend: keep Cconws off the picture */

#ifndef FRUA_BWMODE
	/* Default all-white (bits clear) until the first palette arrives. */
	memset(s_pat, 0, sizeof s_pat);
	memset(s_lvl, 16, sizeof s_lvl);     /* = the all-white patterns */
#else
	memset(g_dsp_ink, 0, sizeof g_dsp_ink);
	g_dsp_ink[0] = 1;                   /* index 0 = black until a palette lands */
#endif

	s_surface.width  = SURF_W;
	s_surface.height = SURF_H;
	s_surface.pitch  = SURF_W;
	s_surface.pixels = s_chunky;
	g_dsp_mono_active = 1;
#ifdef FRUA_BWMODE
	dbg_log("sthigh: 640x400 mono, ENGINE B&W 480x300 1:1 up");
#else
	dbg_log("sthigh: 640x400 mono (4x4 Bayer, 17 levels) up");
#endif
	return 0;
}

static void sthigh_shutdown(void)
{
	if (s_save_rez >= 0) {
		Setscreen(s_save_log, s_save_phys, (short)s_save_rez);
		Setpalette(s_save_pal);          /* after the mode: the VDI reinit first */
		s_save_rez = -1;
	}
	if (s_screen_raw) { Mfree(s_screen_raw); s_screen_raw = NULL; s_screen = NULL; }
	if (s_chunky)     { Mfree(s_chunky); s_chunky = NULL; }
	if (s_shadow)     { Mfree(s_shadow); s_shadow = NULL; }
}

static dsp_surface_t *sthigh_surface(void)
{
	return &s_surface;
}

#ifdef FRUA_BWMODE

/* Engine-B&W: pack colour-indexed rows 1:1 into the centred 480x300 window
 * through the luminance ink LUT. A SET screen bit renders BLACK on ST High
 * (raw-stripe-proven 2026-07-16). The mapping is DIRECT luminance: a DARK
 * index (g_dsp_ink == 1) sets the bit = BLACK ink, a BRIGHT index clears
 * it = WHITE paper — verified against real Mac-mono FRUA (BasiliskII
 * screenshots, 2026-07-16): the play screen keeps the colour game's dark
 * panels (black, white text) and light chips (white, black text); an
 * earlier luminance-INVERSE mapping here rendered every panel and chip
 * inverted for twelve legs while the pure-art paths happened to cancel.
 * The engine's mono art writers chain onto this: a SET .TLB art bit is
 * art-WHITE and lands in chunky as the BRIGHT class (canonical 15) — see
 * THE MONO INK MODEL at the mono PLANAR PAGE in boot.c. */
#ifdef FRUA_MONOPROF
static long s_mono_wrote;       /* rows the packed diff actually rewrote */
#endif

/* Pack + PACKED-SHADOW diff. Each row span [x0, x0+w) is packed once (8 chunky
 * bytes -> 1 screen byte via the g_dsp_ink 0/1 LUT) into `tmp`, then diffed in
 * PACKED space (w/8 bytes) against the packed shadow; the screen + shadow are
 * rewritten only when the packed row changed (or `force`). This replaces the
 * old "memcmp 480 B of chunky, then re-pack changed rows, then memcpy 480 B to
 * a chunky shadow" — the #16 diff-present hotspot — with a single pass over
 * ~SURF_W/8-byte rows: ~1.5x less memory traffic on the 8 MHz ST, byte-identical
 * output (the packed diff can only skip a write when the visible bytes are
 * already correct). `force` is set for full-repacks and rect presents (known
 * dirty); the full-surface diff present passes force=0 so this self-diffs. */
static void hi_blit_rows(short x0, short w, short y0, short h, int force)
{
	short y;
	short nb = (short)(w >> 3);            /* packed bytes in this span     */
	short sb = (short)(x0 >> 3);           /* packed-byte offset in the row */
	unsigned char tmp[SURF_W / 8];         /* one packed row span (<=60 B)  */

	for (y = 0; y < h; y++) {
		short yy = (short)(y0 + y);
		const unsigned char *s = s_chunky + (long)yy * SURF_W + x0;
		unsigned char *sh = s_shadow + (long)yy * (SURF_W / 8) + sb;
		short i;

		/* pack the span into tmp — shift-ACCUMULATE form (byte-identical
		 * to the fixed-shift form; on the 68000 `add.l d0,d0` + a
		 * LUT-load-folded `or.b` per pixel, no variable lsl). */
		for (i = 0; i < nb; i++) {
			unsigned b = g_dsp_ink[s[0]];
			b = (b << 1) | g_dsp_ink[s[1]];
			b = (b << 1) | g_dsp_ink[s[2]];
			b = (b << 1) | g_dsp_ink[s[3]];
			b = (b << 1) | g_dsp_ink[s[4]];
			b = (b << 1) | g_dsp_ink[s[5]];
			b = (b << 1) | g_dsp_ink[s[6]];
			b = (b << 1) | g_dsp_ink[s[7]];
			tmp[i] = (unsigned char)b;
			s += 8;
		}
		if (force || memcmp(tmp, sh, (size_t)nb) != 0) {
			unsigned char *d = s_screen
			    + (long)(BW_OY + yy) * LINE_BYTES + (BW_OX >> 3) + sb;
			memcpy(d, tmp, (size_t)nb);
			memcpy(sh, tmp, (size_t)nb);
#ifdef FRUA_MONOPROF
			s_mono_wrote++;
#endif
		}
	}
}

#else /* colour-dither mode */

/* Convert logical rows [y0, y0+h) x [x0, x0+w): each logical row packs into
 * TWO screen rows, four logical pixels per byte, through the dither LUTs.
 * x0 and w are 4-pixel aligned (one screen byte = 4 logical pixels). The
 * colour path keeps the chunky shadow and always writes; `force` (a mono-only
 * concept) is ignored here. */
static void hi_blit_rows(short x0, short w, short y0, short h, int force)
{
	short y, i;
	(void)force;

	for (y = 0; y < h; y++) {
		short yy = (short)(y0 + y);
		const unsigned char *src = s_chunky + (long)yy * SURF_W + x0;
		unsigned char *d0 = s_screen + (long)(yy * 2) * LINE_BYTES + (x0 >> 2);
		unsigned char *d1 = d0 + LINE_BYTES;
		const unsigned char (*t)[256] = s_pat[yy & 1][0];
		const unsigned char (*b)[256] = s_pat[yy & 1][1];

		for (i = 0; i < w; i += 4) {
			unsigned char c0 = src[i], c1 = src[i + 1];
			unsigned char c2 = src[i + 2], c3 = src[i + 3];

			*d0++ = (unsigned char)(t[0][c0] | t[1][c1] | t[2][c2] | t[3][c3]);
			*d1++ = (unsigned char)(b[0][c0] | b[1][c1] | b[2][c2] | b[3][c3]);
		}
		memcpy(s_shadow + (long)yy * SURF_W + x0, src, (size_t)w);
	}
}

#endif /* FRUA_BWMODE */

#ifdef FRUA_MONOPROF
#include "input.h"                      /* plat_ticks (200 Hz = 5 ms) */
/* Build-flagged mono present profiler (-DFRUA_MONOPROF). Counts, per 40-call
 * window: full re-packs (force_full), diff full-presents + rows they packed,
 * rect presents + rows, set_palette-driven force_full arms, and the 200 Hz
 * ticks (5 ms each) spent INSIDE present — to see where the mono frame time
 * goes, in the guest's own timebase. Dumps to conout. */
static long s_pf_full, s_pf_diff, s_pf_diffrows, s_pf_rect, s_pf_rectrows;
static long s_pf_setpal, s_pf_calls, s_pf_ticks;
/* Present-caller attribution — lives in compat/quickdraw.c (profiling-only
 * layering breach, ifdef-scoped): counts per stamp tag, see quickdraw.c. */
extern long g_qdp_counts[8];
static void mono_prof_tick(void)
{
	if (++s_pf_calls < 40)
		return;
	dbg_log_num("monoprof full-repacks ", s_pf_full);
	dbg_log_num("monoprof diff-presents", s_pf_diff);
	dbg_log_num("monoprof diff-rows    ", s_pf_diffrows);
	dbg_log_num("monoprof rect-presents", s_pf_rect);
	dbg_log_num("monoprof rect-rows    ", s_pf_rectrows);
	dbg_log_num("monoprof setpal-arms  ", s_pf_setpal);
	dbg_log_num("monoprof ticks-in-pres", s_pf_ticks);    /* 5 ms units */
	dbg_log_num("monoprof src other    ", g_qdp_counts[0]);
	dbg_log_num("monoprof src jt1128   ", g_qdp_counts[1]);
	dbg_log_num("monoprof src jt1146   ", g_qdp_counts[2]);
	dbg_log_num("monoprof src cycle    ", g_qdp_counts[3]);
	dbg_log_num("monoprof src cursor   ", g_qdp_counts[4]);
	dbg_log_num("monoprof src l2d3e    ", g_qdp_counts[5]);
	dbg_log_num("monoprof src pfull    ", g_qdp_counts[6]);
	dbg_log_num("monoprof skipped-clean", g_qdp_counts[7]);
	{
		short k;
		for (k = 0; k < 8; k++)
			g_qdp_counts[k] = 0;
	}
	s_pf_full = s_pf_diff = s_pf_diffrows = 0;
	s_pf_rect = s_pf_rectrows = s_pf_setpal = s_pf_calls = 0;
	s_pf_ticks = 0;
}
#endif

static void sthigh_present(void)
{
#ifdef FRUA_MONOPROF
	unsigned long t0 = plat_ticks();
	s_mono_wrote = 0;
#endif

	if (s_force_full) {
		hi_blit_rows(0, SURF_W, 0, SURF_H, 1);
		s_force_full = 0;
#ifdef FRUA_MONOPROF
		s_pf_ticks += (long)(plat_ticks() - t0);
		s_pf_full++; mono_prof_tick();
#endif
		return;
	}
#ifdef FRUA_BWMODE
	/* #16: one self-diffing pass — hi_blit_rows packs each row once and
	 * rewrites only the rows whose PACKED bytes changed (packed shadow). No
	 * separate full-surface chunky memcmp. */
	hi_blit_rows(0, SURF_W, 0, SURF_H, 0);
#ifdef FRUA_MONOPROF
	s_pf_diffrows += s_mono_wrote;
#endif
#else
	{
		short y;
		for (y = 0; y < SURF_H; y++) {
			if (memcmp(s_chunky + (long)y * SURF_W,
			           s_shadow + (long)y * SURF_W, SURF_W) != 0) {
				hi_blit_rows(0, SURF_W, y, 1, 0);
#ifdef FRUA_MONOPROF
				s_pf_diffrows++;
#endif
			}
		}
	}
#endif
#ifdef FRUA_MONOPROF
	s_pf_ticks += (long)(plat_ticks() - t0);
	s_pf_diff++; mono_prof_tick();
#endif
}

static void sthigh_present_rect(short x, short y, short w, short h)
{
	short x1;

	if (x < 0) { w = (short)(w + x); x = 0; }
	if (y < 0) { h = (short)(h + y); y = 0; }
	if (x + w > SURF_W) w = (short)(SURF_W - x);
	if (y + h > SURF_H) h = (short)(SURF_H - y);
	if (w <= 0 || h <= 0)
		return;

#ifdef FRUA_BWMODE
	x1 = (short)((x + w + 7) & ~7);         /* 8-pixel screen bytes  */
	x  = (short)(x & ~7);
#else
	x1 = (short)((x + w + 3) & ~3);         /* 4-logical-pixel bytes */
	x  = (short)(x & ~3);
#endif
	hi_blit_rows(x, (short)(x1 - x), y, h, 1);   /* rect is known dirty -> force */
#ifdef FRUA_MONOPROF
	s_pf_rect++; s_pf_rectrows += h; mono_prof_tick();
#endif
}

#ifndef FRUA_BWMODE
static unsigned char s_rgb[256][3];     /* the palette, for monolevel.h */
static int           s_frame_up;        /* entries 16..31 = the stone frame */

static void level_set(short idx, short *changed)
{
	short lvl = (short)mono_level(idx, (const unsigned char (*)[3])s_rgb,
	                              s_frame_up);

	if (s_lvl[idx] != lvl) {
		pat_entry(idx, lvl);
		*changed = 1;
	}
}
#endif

static void sthigh_set_palette(const dsp_color_t *colors, short first, short count)
{
	short i;
	short changed = 0;

	if (first < 0 || count <= 0 || first >= 256)
		return;
	if (first + count > 256)
		count = (short)(256 - first);
#ifndef FRUA_BWMODE
	/* Each entry's level by monolevel.h: the Mac's B&W chrome for the
	 * frame and text entries while the frame is up, the photographic
	 * dither for the rest. */
	for (i = 0; i < count; i++) {
		s_rgb[first + i][0] = (unsigned char)colors[i].r;
		s_rgb[first + i][1] = (unsigned char)colors[i].g;
		s_rgb[first + i][2] = (unsigned char)colors[i].b;
	}
	{
		int up = mono_frame_up((const unsigned char (*)[3])s_rgb);

		if (up != s_frame_up) {
			s_frame_up = up;
			for (i = 0; i < 32; i++)
				level_set(i, &changed);
		}
	}
	for (i = 0; i < count; i++)
		level_set((short)(first + i), &changed);
#else
	for (i = 0; i < count; i++) {
		short idx = (short)(first + i);
		short lum = (short)((2 * colors[i].r
		                   + 5 * colors[i].g
		                   + colors[i].b) >> 3);
		unsigned char ink;

		ink = (unsigned char)(lum < 112);
		if (g_dsp_ink[idx] != ink)
			changed = 1;
		g_dsp_ink[idx] = ink;
	}
#endif
	/* Re-pack the already-converted rows ONLY when the RENDERING mapping
	 * actually moved (#152). The engine re-installs identical palette
	 * bands constantly (the HUD text colours, the FRAME chrome band, the
	 * per-recompose port_clut_install calls), and the fire/torch cycle
	 * rotates RGB values whose 1-bit ink class (or 5-level dither class)
	 * often lands unchanged — each of those armed a full 480x300 re-pack
	 * for a visually identical screen. A no-op mapping write now costs
	 * nothing. */
	if (changed)
		s_force_full = 1;
#ifdef FRUA_MONOPROF
	if (changed)
		s_pf_setpal++;
#endif
}

static const dsp_backend_t sthigh_backend = {
	"Atari ST high (640x400 mono, 4x4 dither)",
	sthigh_init,
	sthigh_shutdown,
	sthigh_surface,
	sthigh_present,
	sthigh_present_rect,
	sthigh_set_palette,
	1,                      /* single-buffered: present writes the live screen */
};

const dsp_backend_t *dsp_backend_sthigh(void)
{
	return &sthigh_backend;
}
