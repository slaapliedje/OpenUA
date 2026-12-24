/* VM system services (ADR-0027): console, alerts, the clock, memory. */
#ifdef FRUA_VM

#include <stdlib.h>
#include <string.h>

#include "plat_sys.h"
#include "vmcall.h"

void plat_console_puts(const char *s)
{
	if (s != NULL)
		vmcall1(VM_PUTS, s);
}

int plat_console_getc(void)
{
	return 0;
}

void plat_alert(const char *text)
{
	vmcall1(VM_ALERT, text);
}

/* The Mac's FreeMem/MaxMem: the engine sizes caches from it. */
unsigned long plat_mem_largest_free(void)
{
	return (unsigned long)vmcall0(VM_MEM_FREE);
}

void plat_get_datetime(struct plat_datetime *out)
{
	long v[6];

	if (out == NULL)
		return;
	vmcall1(VM_DATETIME, v);
	out->year   = (int)v[0];
	out->month  = (int)v[1];
	out->day    = (int)v[2];
	out->hour   = (int)v[3];
	out->minute = (int)v[4];
	out->second = (int)v[5];
}

int plat_have_blitter(void)
{
	return 0;
}

void *plat_stram_alloc(long bytes)
{
	return malloc((size_t)bytes);	/* no DMA-reachable memory to prefer */
}

int plat_cpu_boost(void)
{
	return 0;
}

void plat_cpu_boost_restore(void)
{
}

/* The guest's stack is the host's to size (uavm gives it plenty). */
int plat_run_big_stack(int (*fn)(void))
{
	return fn();
}

#endif /* FRUA_VM */
