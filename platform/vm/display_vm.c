/*
 * VM display backend (ADR-0027): the engine's 320x200 chunky surface is
 * handed to the host, which shows it in a window through the palette.
 *
 * The host keeps the frame as indices and the palette beside it, so a
 * palette write recolours what is shown without touching the pixels: this
 * is a hardware-palette backend (hw_palette), and like AGA and the X11
 * PseudoColor screen the write rides with the next present
 * (palette_with_present), or an outgoing picture would show in the
 * incoming colours.
 */
#ifdef FRUA_VM

#include <stdlib.h>
#include <string.h>

#include "display.h"
#include "dbglog.h"
#include "vmcall.h"

#define GW  320
#define GH  200

static unsigned char *s_chunky;
static dsp_surface_t  s_surface;
static dsp_backend_t  s_vm_backend;

static int vm_init(short want_w, short want_h)
{
	(void)want_w; (void)want_h;
	s_chunky = calloc((size_t)GW * GH, 1);
	if (s_chunky == NULL)
		return 1;
	if (vmcall2(VM_DISPLAY_INIT, GW, GH) != 0) {
		dbg_log("vm: the host has no display");
		return 1;
	}
	s_surface.width  = GW;
	s_surface.height = GH;
	s_surface.pitch  = GW;
	s_surface.pixels = s_chunky;
	return 0;
}

static void vm_shutdown(void)
{
	vmcall0(VM_DISPLAY_SHUTDOWN);
}

static dsp_surface_t *vm_surface(void)
{
	return &s_surface;
}

static void vm_present(void)
{
	vmcall4(VM_PRESENT, s_chunky, GW, 0, GH);
}

static void vm_present_rect(short x, short y, short w, short h)
{
	(void)x; (void)w;
	if (y < 0) { h = (short)(h + y); y = 0; }
	if (y + h > GH) h = (short)(GH - y);
	if (h <= 0)
		return;
	vmcall4(VM_PRESENT, s_chunky, GW, y, y + h);
}

static void vm_set_palette(const dsp_color_t *colors, short first, short count)
{
	if (count <= 0 || first < 0 || first >= 256)
		return;
	if (first + count > 256)
		count = (short)(256 - first);
	vmcall4(VM_PALETTE, colors, first, count, (long)sizeof *colors);
}

static dsp_backend_t s_vm_backend = {
	"vm",
	vm_init,
	vm_shutdown,
	vm_surface,
	vm_present,
	vm_present_rect,
	vm_set_palette,
	1,		/* pages: the host keeps one frame                  */
	1,		/* hw_palette: the host holds indices               */
	0,		/* palette_self_invalidates                         */
	1,		/* palette_with_present                             */
	0		/* palette_needs_present                            */
};

const dsp_backend_t *dsp_detect(void)
{
	return &s_vm_backend;
}

/* The engine's pointer is the shim's software composite. */
int  plat_cursor_active(void) { return 0; }
void plat_cursor_set_sprite(const unsigned short *rgb565, const unsigned short *mask,
                            short hotx, short hoty)
{ (void)rgb565; (void)mask; (void)hotx; (void)hoty; }
void plat_cursor_show(int visible) { (void)visible; }
void plat_cursor_obscure(void) { }

long dsp_vdo_cookie(void) { return 0; }

/* No planar colour bands on a chunky display: callers check for NULL. */
const unsigned char *dsp_planar_remap(short *nbands, short *screen_h)
{
	if (nbands)   *nbands = 0;
	if (screen_h) *screen_h = 0;
	return NULL;
}

#endif /* FRUA_VM */
