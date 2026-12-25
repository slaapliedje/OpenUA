/*
 * Mac display backend (ADR-0028): the engine's 320x200 chunky surface is
 * an 8-bit PixMap of our own whose colour table is the engine's palette,
 * and CopyBits puts it in a window, doubled. Colour QuickDraw maps the
 * colours to whatever the screen is set to.
 *
 * As on the VM a palette write recolours the whole frame at the next
 * present (hw_palette, palette_with_present): the window holds colours,
 * not indices, so a present after a palette change copies every row.
 */
#ifdef FRUA_MAC

#include <stdlib.h>
#include <string.h>

#include "mac_tb.h"
#include "display.h"
#include "dbglog.h"

static unsigned char *s_chunky;
static dsp_surface_t  s_surface;
static WindowPtr      s_win;
static PixMapHandle   s_pm;
static CTabHandle     s_ct;
static int            s_pal_dirty;

WindowPtr mac_window(void)
{
	return s_win;
}

static void blit_rows(short y0, short y1)
{
	Rect src, dst;
	GrafPtr old;

	if (s_win == NULL || y1 <= y0)
		return;
	GetPort(&old);
	SetPort((GrafPtr)s_win);
	SetRect(&src, 0, y0, MAC_GW, y1);
	SetRect(&dst, 0, y0 * MAC_SCALE, MAC_GW * MAC_SCALE, y1 * MAC_SCALE);
	ForeColor(blackColor);
	BackColor(whiteColor);
	CopyBits((BitMap *)*s_pm, &((GrafPtr)s_win)->portBits, &src, &dst, srcCopy, NULL);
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

	scr = qd.screenBits.bounds;
	r.left = (short)((scr.right - scr.left - MAC_GW * MAC_SCALE) / 2);
	if (r.left < 0) r.left = 0;
	r.top = (short)(GetMBarHeight() + 20);
	r.right = (short)(r.left + MAC_GW * MAC_SCALE);
	r.bottom = (short)(r.top + MAC_GH * MAC_SCALE);
	s_win = NewCWindow(NULL, &r, "\pOpenUA", true, noGrowDocProc,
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

	if (s_ct == NULL || count <= 0 || first < 0 || first >= 256)
		return;
	if (first + count > 256)
		count = (short)(256 - first);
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
