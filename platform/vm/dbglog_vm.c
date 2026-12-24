/* VM debug log (ADR-0027): each line goes to the host, which writes
 * DBG.LOG in the game folder (and stderr with UAVM_LOG=1). */
#ifdef FRUA_VM

#include <string.h>

#include "dbglog.h"
#include "vmcall.h"

static void num_to_dec(long v, char *out)
{
	char tmp[12];
	int  n = 0, neg = 0, i = 0;
	unsigned long u;

	if (v < 0) { neg = 1; u = (unsigned long)(-v); } else u = (unsigned long)v;
	if (u == 0) tmp[n++] = '0';
	while (u) { tmp[n++] = (char)('0' + (u % 10)); u /= 10; }
	if (neg) out[i++] = '-';
	while (n) out[i++] = tmp[--n];
	out[i] = '\0';
}

static void log_line(const char *a, const char *b)
{
	char buf[256];
	size_t la = strlen(a), lb = strlen(b);

	if (la > sizeof buf - 1) la = sizeof buf - 1;
	if (lb > sizeof buf - 1 - la) lb = sizeof buf - 1 - la;
	memcpy(buf, a, la);
	memcpy(buf + la, b, lb);
	buf[la + lb] = '\0';
	vmcall1(VM_LOG, buf);
}

void dbg_file_str(const char *label, const char *value)
{
	log_line(label != NULL ? label : "", value != NULL ? value : "");
}

void dbg_file_num(const char *label, long value)
{
	char num[12];

	num_to_dec(value, num);
	log_line(label != NULL ? label : "", num);
}

void dbg_log(const char *msg)
{
	log_line(msg != NULL ? msg : "(null)", "");
}

void dbg_log_num(const char *label, long value)
{
	dbg_file_num(label, value);
}

void dbg_trace(const char *tag, long a, long b)
{
	(void)tag; (void)a; (void)b;
}

void dbg_trace_dump(void)
{
}

void dbg_log_screen_owned(void)
{
	/* the log never draws: nothing to hand over */
}

#endif /* FRUA_VM */
