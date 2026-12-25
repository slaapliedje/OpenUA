/* Mac system services (ADR-0028): the Toolbox, memory, the stack, the
 * clock, alerts. */
#ifdef FRUA_MAC

#include <stdlib.h>
#include <string.h>

#include "mac_tb.h"
#include "plat_sys.h"

#define STACK_BYTES (256L * 1024L)	/* the Amiga runs it on 256 KB */

static int s_tb_up;

void mac_toolbox_init(void)
{
	if (s_tb_up)
		return;
	s_tb_up = 1;
	InitGraf(&qd.thePort);
	InitFonts();
	InitWindows();
	InitMenus();
	TEInit();
	InitDialogs(NULL);
	InitCursor();
	FlushEvents(everyEvent, 0);
}

/* The stack is the top of the partition and the heap may not grow into
 * the space below it: lower the heap's limit before it grows, then let it
 * have the rest. The engine's whole life runs on this stack. */
int plat_run_big_stack(int (*fn)(void))
{
	Ptr base = LMGetCurStackBase();

	if ((long)LMGetApplLimit() > (long)base - STACK_BYTES)
		SetApplLimit(base - STACK_BYTES);
	MaxApplZone();
	MoreMasters();
	MoreMasters();
	mac_toolbox_init();
	return fn();
}

void plat_console_puts(const char *s)
{
	(void)s;			/* no console: the log is DBG.LOG */
}

int plat_console_getc(void)
{
	return 0;
}

void plat_alert(const char *text)
{
	Str255 p;
	size_t n = text ? strlen(text) : 0;

	mac_toolbox_init();
	if (n > 255)
		n = 255;
	p[0] = (unsigned char)n;
	memcpy(p + 1, text, n);
	ParamText(p, "\p", "\p", "\p");
	/* No ALRT resource of our own yet: the System's stop alert sound and
	 * a plain dialog would need one, so beep and carry on. */
	SysBeep(10);
}

int mac_has_color_qd(void)
{
	SysEnvRec env;

	if (SysEnvirons(1, &env) != noErr)
		return 0;
	return env.hasColorQD ? 1 : 0;
}

int mac_mono_screen(void)
{
	GDHandle gd;

	if (!mac_has_color_qd())
		return 1;
	gd = GetMainDevice();
	return (gd != NULL && (**(**gd).gdPMap).pixelSize == 1) ? 1 : 0;
}

unsigned long plat_mem_largest_free(void)
{
	return (unsigned long)MaxBlock();
}

void plat_get_datetime(struct plat_datetime *out)
{
	unsigned long secs;
	DateTimeRec d;

	if (out == NULL)
		return;
	GetDateTime(&secs);
	SecondsToDate(secs, &d);
	out->year   = d.year;
	out->month  = d.month;
	out->day    = d.day;
	out->hour   = d.hour;
	out->minute = d.minute;
	out->second = d.second;
}

int plat_have_blitter(void) { return 0; }

void *plat_stram_alloc(long bytes)
{
	return malloc((size_t)bytes);
}

int  plat_cpu_boost(void) { return 0; }
void plat_cpu_boost_restore(void) { }

#endif /* FRUA_MAC */
