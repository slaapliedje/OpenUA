/*
 * Mac display backend (ADR-0028): the engine's 320x200 chunky surface is
 * an 8-bit PixMap of our own whose colour table is the engine's palette,
 * and CopyBits puts it in a window, doubled. Colour QuickDraw maps the
 * colours to whatever the screen is set to.
 *
 * As on the VM a palette write recolours the whole frame at the next
 * present (hw_palette, palette_with_present): the window holds colours,
 * not indices, so a present after a palette change copies every row.
 *
 * Black and white: on a Mac without Color QuickDraw (the 68000 Plus, SE,
 * Classic), or when the main screen is set to 1 bit, each palette entry
 * gets a brightness and the frame is dithered into a 1-bit BitMap with a
 * 4x4 ordered pattern, at 1x on a 512x342 screen and 2x where 640x400
 * fits; QuickDraw's own 8-to-1-bit copy would threshold, not dither.
 */
#ifdef FRUA_MAC

#include <stdlib.h>
#include <string.h>

#include "mac_tb.h"
#include "display.h"
#include "dbglog.h"
#include "monolevel.h"	/* a palette entry's grey level, shared with ST High */

static unsigned char *s_chunky;
static dsp_surface_t  s_surface;
static WindowPtr      s_win;
static PixMapHandle   s_pm;
static CTabHandle     s_ct;
static int            s_pal_dirty;

static int            s_mono;		/* the 1-bit path */
static short          s_scale = MAC_SCALE;
static BitMap         s_bm;		/* the dithered frame */
static unsigned char  s_lvl[256];	/* each entry's level, 0..16 (monolevel.h) */
static unsigned char  s_rgb[256][3];
static int            s_frame_up;	/* entries 16..31 = the stone frame */
/* s_pat[i][y&3] = the 4-pixel pattern of entry i on output row y, bit 3
 * the leftmost (x&3 == 0); 1 = black. */
static unsigned char  s_pat[256][4];

static const unsigned char k_bayer[4][4] = {
	{  0,  8,  2, 10 },
	{ 12,  4, 14,  6 },
	{  3, 11,  1,  9 },
	{ 15,  7, 13,  5 },
};

static void mono_entry(short i)
{
	short y, x;

	for (y = 0; y < 4; y++) {
		unsigned char m = 0;

		for (x = 0; x < 4; x++)
			if (s_lvl[i] <= k_bayer[y][x])
				m |= (unsigned char)(8 >> x);
		s_pat[i][y] = m;
	}
}

/* Dither source rows y0..y1-1 into the BitMap. */
static void mono_rows(short y0, short y1)
{
	short y, oy, sub;
	long ob = s_bm.rowBytes;

	for (y = y0; y < y1; y++) {
		const unsigned char *src = s_chunky + (long)y * MAC_GW;

		for (sub = 0; sub < s_scale; sub++) {
			unsigned char *dst;
			short x, r;

			oy = (short)(y * s_scale + sub);
			r = (short)(oy & 3);
			dst = (unsigned char *)s_bm.baseAddr + (long)oy * ob;
			if (s_scale == 1) {
				/* 8 source pixels a byte: x&3 picks the bit */
				for (x = 0; x < MAC_GW; x += 8) {
					const unsigned char *s8 = src + x;
					unsigned char b;

					b  = (unsigned char)(((s_pat[s8[0]][r] >> 3) & 1) << 7);
					b |= (unsigned char)(((s_pat[s8[1]][r] >> 2) & 1) << 6);
					b |= (unsigned char)(((s_pat[s8[2]][r] >> 1) & 1) << 5);
					b |= (unsigned char)(( s_pat[s8[3]][r]       & 1) << 4);
					b |= (unsigned char)(((s_pat[s8[4]][r] >> 3) & 1) << 3);
					b |= (unsigned char)(((s_pat[s8[5]][r] >> 2) & 1) << 2);
					b |= (unsigned char)(((s_pat[s8[6]][r] >> 1) & 1) << 1);
					b |= (unsigned char)(  s_pat[s8[7]][r]       & 1);
					*dst++ = b;
				}
			} else {
				/* 4 source pixels a byte, 2 output bits each:
				 * an even pixel takes columns 0-1, an odd 2-3 */
				for (x = 0; x < MAC_GW; x += 4) {
					const unsigned char *s4 = src + x;
					unsigned char b;

					b  = (unsigned char)((s_pat[s4[0]][r] & 0x0C) << 4);
					b |= (unsigned char)((s_pat[s4[1]][r] & 0x03) << 4);
					b |= (unsigned char)((s_pat[s4[2]][r] & 0x0C));
					b |= (unsigned char)((s_pat[s4[3]][r] & 0x03));
					*dst++ = b;
				}
			}
		}
	}
}

WindowPtr mac_window(void)
{
	return s_win;
}

short mac_scale(void)
{
	return s_scale;
}

static void blit_rows(short y0, short y1)
{
	Rect src, dst;
	GrafPtr old;

	if (s_win == NULL || y1 <= y0)
		return;
	GetPort(&old);
	SetPort((GrafPtr)s_win);
	ForeColor(blackColor);
	BackColor(whiteColor);
	if (s_mono) {
		mono_rows(y0, y1);
		SetRect(&src, 0, y0 * s_scale, MAC_GW * s_scale, y1 * s_scale);
		CopyBits(&s_bm, &((GrafPtr)s_win)->portBits, &src, &src, srcCopy, NULL);
	} else {
		SetRect(&src, 0, y0, MAC_GW, y1);
		SetRect(&dst, 0, y0 * s_scale, MAC_GW * s_scale, y1 * s_scale);
		CopyBits((BitMap *)*s_pm, &((GrafPtr)s_win)->portBits, &src, &dst, srcCopy, NULL);
	}
	SetPort(old);
}

void mac_redraw(void)
{
	blit_rows(0, MAC_GH);
}

static int mac_init(short want_w, short want_h)
{
	Rect r, scr;
	short i;

	(void)want_w; (void)want_h;
	mac_toolbox_init();
	s_chunky = calloc((size_t)MAC_GW * MAC_GH, 1);
	if (s_chunky == NULL)
		return 1;
	s_mono = mac_mono_screen();
	scr = qd.screenBits.bounds;
	if (s_mono) {
		/* 2x if a doubled window fits under the menu bar and a title */
		s_scale = (scr.right - scr.left >= MAC_GW * 2
		           && scr.bottom - scr.top >= MAC_GH * 2 + GetMBarHeight() + 20)
		          ? 2 : 1;
		s_bm.rowBytes = (short)(((MAC_GW * s_scale + 15) / 16) * 2);
		SetRect(&s_bm.bounds, 0, 0, (short)(MAC_GW * s_scale), (short)(MAC_GH * s_scale));
		s_bm.baseAddr = (Ptr)calloc((size_t)s_bm.rowBytes * MAC_GH * s_scale, 1);
		if (s_bm.baseAddr == NULL)
			return 1;
		for (i = 0; i < 256; i++)
			mono_entry(i);		/* black until the palette comes */
		dbg_log_num("mac: black and white, scale ", s_scale);
		goto window;
	}

	s_ct = (CTabHandle)NewHandleClear(sizeof(ColorTable) + 255 * sizeof(ColorSpec));
	if (s_ct == NULL)
		return 1;
	HLock((Handle)s_ct);
	(*s_ct)->ctSeed  = GetCTSeed();
	(*s_ct)->ctFlags = 0;
	(*s_ct)->ctSize  = 255;
	for (i = 0; i < 256; i++)
		(*s_ct)->ctTable[i].value = i;

	s_pm = NewPixMap();
	if (s_pm == NULL)
		return 1;
	HLock((Handle)s_pm);
	DisposeCTable((*s_pm)->pmTable);
	(*s_pm)->baseAddr   = (Ptr)s_chunky;
	(*s_pm)->rowBytes   = MAC_GW | 0x8000;
	SetRect(&(*s_pm)->bounds, 0, 0, MAC_GW, MAC_GH);
	(*s_pm)->pixelType  = 0;
	(*s_pm)->pixelSize  = 8;
	(*s_pm)->cmpCount   = 1;
	(*s_pm)->cmpSize    = 8;
	(*s_pm)->pmTable    = s_ct;

window:
	r.left = (short)((scr.right - scr.left - MAC_GW * s_scale) / 2);
	if (r.left < 0) r.left = 0;
	r.top = (short)(GetMBarHeight() + 20);
	if (r.top + MAC_GH * s_scale > scr.bottom)
		r.top = (short)(scr.bottom - MAC_GH * s_scale);
	r.right = (short)(r.left + MAC_GW * s_scale);
	r.bottom = (short)(r.top + MAC_GH * s_scale);
	if (mac_has_color_qd())
		s_win = NewCWindow(NULL, &r, "\pOpenUA", true, noGrowDocProc,
		                   (WindowPtr)-1L, false, 0);
	else
		s_win = NewWindow(NULL, &r, "\pOpenUA", true, noGrowDocProc,
		                  (WindowPtr)-1L, false, 0);
	if (s_win == NULL) {
		dbg_log("mac: no window");
		return 1;
	}
	SetPort((GrafPtr)s_win);
	HideCursor();			/* the engine draws its own pointer */
	s_surface.width  = MAC_GW;
	s_surface.height = MAC_GH;
	s_surface.pitch  = MAC_GW;
	s_surface.pixels = s_chunky;
	return 0;
}

static void mac_shutdown(void)
{
	if (s_win != NULL) {
		ShowCursor();
		DisposeWindow(s_win);
		s_win = NULL;
	}
}

static dsp_surface_t *mac_surface(void)
{
	return &s_surface;
}

static void mac_present(void)
{
	s_pal_dirty = 0;
	blit_rows(0, MAC_GH);
	mac_pump();
}

static void mac_present_rect(short x, short y, short w, short h)
{
	(void)x; (void)w;
	if (s_pal_dirty) {
		mac_present();
		return;
	}
	if (y < 0) { h = (short)(h + y); y = 0; }
	if (y + h > MAC_GH) h = (short)(MAC_GH - y);
	if (h > 0)
		blit_rows(y, (short)(y + h));
	mac_pump();
}

static void mac_set_palette(const dsp_color_t *colors, short first, short count)
{
	short i;

	if ((s_ct == NULL && !s_mono) || count <= 0 || first < 0 || first >= 256)
		return;
	if (first + count > 256)
		count = (short)(256 - first);
	if (s_mono) {
		/* each entry's level by monolevel.h: the Mac's own B&W chrome
		 * for the frame and text entries while the frame is up, the
		 * photographic dither for the rest */
		int up;

		for (i = 0; i < count; i++) {
			s_rgb[first + i][0] = (unsigned char)colors[i].r;
			s_rgb[first + i][1] = (unsigned char)colors[i].g;
			s_rgb[first + i][2] = (unsigned char)colors[i].b;
		}
		up = mono_frame_up((const unsigned char (*)[3])s_rgb);
		if (up != s_frame_up) {
			s_frame_up = up;
			for (i = 0; i < 32; i++) {
				s_lvl[i] = (unsigned char)mono_level(i,
				    (const unsigned char (*)[3])s_rgb, up);
				mono_entry(i);
			}
		}
		for (i = 0; i < count; i++) {
			s_lvl[first + i] = (unsigned char)mono_level(first + i,
			    (const unsigned char (*)[3])s_rgb, up);
			mono_entry((short)(first + i));
		}
		s_pal_dirty = 1;
		return;
	}
	for (i = 0; i < count; i++) {
		ColorSpec *cs = &(*s_ct)->ctTable[first + i];
		cs->rgb.red   = (unsigned short)(colors[i].r * 257);
		cs->rgb.green = (unsigned short)(colors[i].g * 257);
		cs->rgb.blue  = (unsigned short)(colors[i].b * 257);
	}
	(*s_ct)->ctSeed = GetCTSeed();	/* QuickDraw rebuilds its mapping */
	s_pal_dirty = 1;
}

static dsp_backend_t s_mac_backend = {
	"mac",
	mac_init,
	mac_shutdown,
	mac_surface,
	mac_present,
	mac_present_rect,
	mac_set_palette,
	1,		/* pages: the window is the frame                   */
	1,		/* hw_palette: the next present recolours it all    */
	0,		/* palette_self_invalidates                         */
	1,		/* palette_with_present                             */
	0		/* palette_needs_present                            */
};

const dsp_backend_t *dsp_detect(void)
{
	return &s_mac_backend;
}

int  plat_cursor_active(void) { return 0; }
void plat_cursor_set_sprite(const unsigned short *rgb565, const unsigned short *mask,
                            short hotx, short hoty)
{ (void)rgb565; (void)mask; (void)hotx; (void)hoty; }
void plat_cursor_show(int visible) { (void)visible; }
void plat_cursor_obscure(void) { }

long dsp_vdo_cookie(void) { return 0; }

const unsigned char *dsp_planar_remap(short *nbands, short *screen_h)
{
	if (nbands)   *nbands = 0;
	if (screen_h) *screen_h = 0;
	return NULL;
}

#endif /* FRUA_MAC */
