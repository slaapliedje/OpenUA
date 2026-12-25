/* Mac debug log (ADR-0028): DBG.LOG in the application's folder, one
 * line per call, written through as it goes so a crash keeps it. */
#ifdef FRUA_MAC

#include <string.h>

#include "dbglog.h"
#include "macfs.h"

static short s_ref;
static int s_state;		/* 0 not tried, 1 open, -1 failed */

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
	char buf[258];
	size_t la = strlen(a), lb = strlen(b);
	long n;

	if (s_state == 0) {
		s_state = -1;
		mfs_create("DBG.LOG", 'ttxt', 'TEXT');
		if (mfs_open("DBG.LOG", &s_ref) == 0) {
			mfs_seteof(s_ref, 0);
			s_state = 1;
		}
	}
	if (s_state != 1)
		return;
	if (la > 255) la = 255;
	if (lb > 255 - la) lb = 255 - la;
	memcpy(buf, a, la);
	memcpy(buf + la, b, lb);
	buf[la + lb] = '\r';		/* a Mac text file */
	n = (long)(la + lb + 1);
	mfs_write(s_ref, &n, buf);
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

void dbg_trace(const char *tag, long a, long b) { (void)tag; (void)a; (void)b; }
void dbg_trace_dump(void) { }
void dbg_log_screen_owned(void) { }

#endif /* FRUA_MAC */
