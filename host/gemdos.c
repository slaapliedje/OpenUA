/*
 * GEMDOS for the guest, on the host's own files (ADR-0027), the way
 * Hatari's GEMDOS drive does it: drive C: is one host folder, names are
 * matched without regard to case, and what the program sees of a folder
 * is its 8.3 names in capitals.
 *
 * Also the GEMDOS memory calls, over the guest memory above the program.
 */
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <errno.h>
#include <dirent.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

#include "uavm.h"

#define E_OK     0
#define EINVFN  (-32)
#define EFILNF  (-33)
#define EPTHNF  (-34)
#define ENHNDL  (-35)
#define EACCDN  (-36)
#define EIHNDL  (-37)
#define ENSMEM  (-39)
#define EIMBA   (-40)
#define ENMFIL  (-49)

static char s_root[4096];
static char s_cwd[256] = "\\";		/* the current path on C:, GEMDOS style */

const char *gemdos_root(void) { return s_root; }

void gemdos_init(const char *root)
{
	char *r = realpath(root, NULL);

	if (r == NULL) {
		perror(root);
		exit(1);
	}
	snprintf(s_root, sizeof s_root, "%s", r);
	free(r);
	if (chdir(s_root) != 0) {
		perror(s_root);
		exit(1);
	}
}

/* --- names -------------------------------------------------------------- */

/* dir + name with one separator between, none doubled: a root such as
 * DOS's "C:\" or "C:\UA\" already ends in one (TOS/x86's DOS layer refuses
 * "C:\UA\/frua.rsc"). DOS's own separator on DOS. */
void path_join(char *out, size_t n, const char *dir, const char *name)
{
	size_t l = strlen(dir);
#ifdef __DOS__
	const char *sep = "\\";
#else
	const char *sep = "/";
#endif

	if (l > 0 && (dir[l - 1] == '/' || dir[l - 1] == '\\'))
		sep = "";
	snprintf(out, n, "%s%s%s", dir, sep, name);
}

/* One component, found in a host folder without regard to case. Writes the
 * host's own spelling to out; 0 if there is none (out then holds the name
 * as given, for a file being created). */
static int find_ci(const char *dir, const char *name, char *out, size_t n)
{
#if defined(__DOS__) || defined(_WIN32)
	/* The host ignores case itself: ask for the name, never read the folder
	 * (on DOS every entry read is a DOS call; a load opening files in a
	 * folder of 75 read them all for each component). */
	char p[4096];
	struct stat st;

	snprintf(out, n, "%s", name);
	path_join(p, sizeof p, dir, name);
	return stat(p, &st) == 0;
#else
	DIR *d;
	struct dirent *e;

	snprintf(out, n, "%s", name);
	d = opendir(dir);
	if (d == NULL)
		return 0;
	while ((e = readdir(d)) != NULL) {
		if (strcasecmp(e->d_name, name) == 0) {
			snprintf(out, n, "%s", e->d_name);
			closedir(d);
			return 1;
		}
	}
	closedir(d);
	return 0;
#endif
}

/* A guest path to a host path. Returns 0, or EPTHNF if a folder on the way
 * is missing; the last component need not exist. */
static int host_path_(const char *gp, char *out, size_t n);

/* UAVM_FTRACE=1: every name the guest asks for, and where it went. */
static int host_path(const char *gp, char *out, size_t n)
{
	int r = host_path_(gp, out, n);

#ifdef __DOS__
	audio_poll();		/* each look-up is a stat, slow on some disks */
	midi_pump();
#endif

	if (getenv("UAVM_FTRACE") != NULL)
		fprintf(stderr, "uavm: %u ms path \"%s\" -> %s\n", (unsigned)host_ms(), gp,
		        r ? "(no folder)" : out);
	return r;
}

static int host_path_(const char *gp, char *out, size_t n)
{
	char full[512], *comp[64], *tok, *save;
	int nc = 0, i;
	char cur[4096], found[256];

	if (gp[0] && gp[1] == ':')			/* a drive: there is only C: */
		gp += 2;
	if (gp[0] == '\\' || gp[0] == '/')
		snprintf(full, sizeof full, "%s", gp);
	else
		snprintf(full, sizeof full, "%s\\%s", s_cwd, gp);
	for (tok = strtok_r(full, "\\/", &save); tok; tok = strtok_r(NULL, "\\/", &save)) {
		if (!strcmp(tok, ".") || !*tok)
			continue;
		if (!strcmp(tok, "..")) {
			if (nc > 0) nc--;
			continue;
		}
		if (nc < 64)
			comp[nc++] = tok;
	}
	snprintf(cur, sizeof cur, "%s", s_root);
	for (i = 0; i < nc; i++) {
		int ok = find_ci(cur, comp[i], found, sizeof found);
		char step[4096];

		if (!ok && i < nc - 1)
			return EPTHNF;
		path_join(step, sizeof step, cur, found);
		snprintf(cur, sizeof cur, "%s", step);
	}
	snprintf(out, n, "%s", cur);
	return 0;
}

static int32_t errno_to_gemdos(int e, int path)
{
	switch (e) {
	case ENOENT:  return path ? EPTHNF : EFILNF;
	case ENOTDIR: return EPTHNF;
	case EACCES: case EPERM: case EEXIST: case EISDIR: case ENOTEMPTY:
		return EACCDN;
	case EMFILE: case ENFILE: return ENHNDL;
	default:      return EACCDN;
	}
}

/* --- files -------------------------------------------------------------- */

#define NFILES 64
#define HBASE  6			/* GEMDOS file handles start above the standard 0..5 */
static FILE *s_files[NFILES];

static FILE *file_of(int h)
{
	h -= HBASE;
	return (h >= 0 && h < NFILES) ? s_files[h] : NULL;
}

static int32_t new_handle(FILE *f)
{
	int i;

	for (i = 0; i < NFILES; i++)
		if (s_files[i] == NULL) {
			s_files[i] = f;
			return HBASE + i;
		}
	fclose(f);
	return ENHNDL;
}

static int32_t f_open(uint32_t name, int mode, int create)
{
	char g[256], p[4096];
	FILE *f;
	struct stat st;
	int r;

	guest_str(name, g, sizeof g);
	if ((r = host_path(g, p, sizeof p)) != 0)
		return r;
	if (!create && stat(p, &st) == 0 && S_ISDIR(st.st_mode))
		return EFILNF;
	f = fopen(p, create ? "w+b" : (mode & 3) == 0 ? "rb" : "r+b");
	if (f == NULL)
		return errno_to_gemdos(errno, 0);
	return new_handle(f);
}

/* --- searching: Fsfirst / Fsnext ------------------------------------------ */

/* TOS's pattern match on 8.3 names: name and extension separately, * to the
 * end of its part, ? one character. */
static int part_match(const char *pat, const char *s)
{
	for (; *pat; pat++, s++) {
		if (*pat == '*')
			return 1;
		if (*s == '\0')
			return 0;
		if (*pat != '?' && toupper((unsigned char)*pat) != toupper((unsigned char)*s))
			return 0;
	}
	return *s == '\0';
}

static int tos_match(const char *pat, const char *name)
{
	char pn[16], pe[8], nn[16], ne[8];
	const char *d;

	d = strchr(pat, '.');
	if (d) { snprintf(pn, sizeof pn, "%.*s", (int)(d - pat), pat); snprintf(pe, sizeof pe, "%s", d + 1); }
	else   { snprintf(pn, sizeof pn, "%s", pat); pe[0] = '\0'; }
	d = strrchr(name, '.');
	if (d) { snprintf(nn, sizeof nn, "%.*s", (int)(d - name), name); snprintf(ne, sizeof ne, "%s", d + 1); }
	else   { snprintf(nn, sizeof nn, "%s", name); ne[0] = '\0'; }
	if (!strcmp(pat, "*.*") || !strcmp(pat, "*"))
		return 1;
	return part_match(pn, nn) && part_match(pe, ne);
}

static int valid_83(const char *s)
{
	const char *d = strchr(s, '.');
	size_t n = d ? (size_t)(d - s) : strlen(s);

	if (n == 0 || n > 8)
		return 0;
	if (d && (strchr(d + 1, '.') || strlen(d + 1) > 3))
		return 0;
	return 1;
}

#define MAXFIND 2048
static struct search {
	uint32_t dta;
	int      n, at;
	char   (*names)[14];
	char   (*paths)[256];
} s_search[8];

static void dta_fill(uint32_t dta, const char *host, const char *name)
{
	struct stat st;
	struct tm *tm;
	int i;

	if (stat(host, &st) != 0)
		memset(&st, 0, sizeof st);
	tm = localtime(&st.st_mtime);
	wr8(dta + 21, S_ISDIR(st.st_mode) ? 0x10 : 0);
	wr16(dta + 22, (uint32_t)(tm->tm_hour << 11 | tm->tm_min << 5 | tm->tm_sec / 2));
	wr16(dta + 24, (uint32_t)((tm->tm_year - 80) << 9 | (tm->tm_mon + 1) << 5 | tm->tm_mday));
	wr32(dta + 26, S_ISDIR(st.st_mode) ? 0 : (uint32_t)st.st_size);
	for (i = 0; i < 14; i++)
		wr8(dta + 30 + (uint32_t)i, i < (int)strlen(name) ? (uint32_t)toupper((unsigned char)name[i]) : 0);
}

static uint32_t s_dta = 0;

static int32_t f_snext_from(struct search *s)
{
	if (s->at >= s->n)
		return ENMFIL;
	dta_fill(s->dta, s->paths[s->at], s->names[s->at]);
	s->at++;
	return E_OK;
}

static int32_t f_sfirst(uint32_t spec, int attr)
{
	char g[256], dir[4096], pat[64], *slash;
	struct search *s = NULL;
	DIR *d;
	struct dirent *e;
	int i, r;

	guest_str(spec, g, sizeof g);
	slash = strrchr(g, '\\');
	if (slash == NULL)
		slash = strchr(g, ':') ? strchr(g, ':') : NULL;
	if (slash != NULL) {
		snprintf(pat, sizeof pat, "%s", slash + 1);
		slash[1] = '\0';
		if ((r = host_path(g, dir, sizeof dir)) != 0)
			return r;
	} else {
		snprintf(pat, sizeof pat, "%s", g);
		if ((r = host_path("", dir, sizeof dir)) != 0)
			return r;
	}
	for (i = 0; i < 8; i++)
		if (s_search[i].dta == s_dta) { s = &s_search[i]; break; }
	if (s == NULL)
		for (i = 0; i < 8; i++)
			if (s_search[i].names == NULL || s_search[i].at >= s_search[i].n) { s = &s_search[i]; break; }
	if (s == NULL)
		s = &s_search[0];
	if (s->names == NULL) {
		s->names = malloc(MAXFIND * sizeof *s->names);
		s->paths = malloc(MAXFIND * sizeof *s->paths);
	}
	s->dta = s_dta;
	s->n = s->at = 0;
	d = opendir(dir);
	if (d == NULL)
		return EPTHNF;
	while ((e = readdir(d)) != NULL && s->n < MAXFIND) {
		char hp[4096 + 256];
		struct stat st;

		if (e->d_name[0] == '.' || !valid_83(e->d_name) || !tos_match(pat, e->d_name))
			continue;
		path_join(hp, sizeof hp, dir, e->d_name);
#ifdef __DOS__
		audio_poll();		/* a stat a name: a big folder is slow */
		midi_pump();
#endif
		if (stat(hp, &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode) && !(attr & 0x10))
			continue;
		snprintf(s->names[s->n], 14, "%s", e->d_name);
		snprintf(s->paths[s->n], 256, "%s", hp);
		s->n++;
	}
	closedir(d);
	if (s->n == 0)
		return EFILNF;
	return f_snext_from(s);
}

static int32_t f_snext(void)
{
	int i;

	for (i = 0; i < 8; i++)
		if (s_search[i].dta == s_dta && s_search[i].names != NULL)
			return f_snext_from(&s_search[i]);
	return ENMFIL;
}

/* --- memory ------------------------------------------------------------- */

#define MAXBLK 8192
static struct { uint32_t a, n; } s_blk[MAXBLK];	/* in use, by address */
static int s_nblk;
static uint32_t s_lo, s_hi;			/* the pool */

void mem_init(uint32_t lo, uint32_t hi)
{
	/* until the program shrinks its TPA, it owns everything */
	(void)lo;
	s_lo = s_hi = hi;
}

void mem_shrink_tpa(uint32_t bp, uint32_t newsize)
{
	s_lo = (bp + newsize + 15) & ~15u;
}

static uint32_t gap_after(int i, uint32_t *start)
{
	uint32_t a = i < 0 ? s_lo : s_blk[i].a + s_blk[i].n;
	uint32_t b = i + 1 < s_nblk ? s_blk[i + 1].a : s_hi;

	*start = a;
	return b > a ? b - a : 0;
}

uint32_t mem_largest_free(void)
{
	uint32_t best = 0, st, g;
	int i;

	for (i = -1; i < s_nblk; i++)
		if ((g = gap_after(i, &st)) > best)
			best = g;
	return best;
}

static uint32_t m_alloc(uint32_t n)
{
	uint32_t st, g;
	int i;

	n = (n + 15) & ~15u;
	if (n == 0 || s_nblk >= MAXBLK)
		return 0;
	for (i = -1; i < s_nblk; i++) {
		if ((g = gap_after(i, &st)) >= n) {
			memmove(&s_blk[i + 2], &s_blk[i + 1], (size_t)(s_nblk - i - 1) * sizeof s_blk[0]);
			s_blk[i + 1].a = st;
			s_blk[i + 1].n = n;
			s_nblk++;
			memset(g_ram + st, 0, n);
			return st;
		}
	}
	return 0;
}

static int find_blk(uint32_t a)
{
	int lo = 0, hi = s_nblk - 1;

	while (lo <= hi) {
		int m = (lo + hi) / 2;
		if (s_blk[m].a == a) return m;
		if (s_blk[m].a < a) lo = m + 1; else hi = m - 1;
	}
	return -1;
}

static int32_t m_free(uint32_t a)
{
	int i = find_blk(a);

	if (i < 0)
		return EIMBA;
	memmove(&s_blk[i], &s_blk[i + 1], (size_t)(s_nblk - i - 1) * sizeof s_blk[0]);
	s_nblk--;
	return E_OK;
}

static int32_t m_shrink(uint32_t a, uint32_t n)
{
	int i;

	if (a == rd32(0x10000)) {			/* the program's own TPA */
		mem_shrink_tpa(a, n);
		return E_OK;
	}
	i = find_blk(a);
	if (i < 0)
		return EIMBA;
	n = (n + 15) & ~15u;
	if (n > s_blk[i].n)
		return EIMBA;			/* GEMDOS only shrinks */
	s_blk[i].n = n;
	return E_OK;
}

/* --- the dispatcher ------------------------------------------------------- */

static void once_gemdos(int fn)
{
	static unsigned char seen[0x200];

	if (fn >= 0 && fn < 0x200 && !seen[fn]) {
		seen[fn] = 1;
		if (getenv("UAVM_LOG") != NULL)
			fprintf(stderr, "uavm: GEMDOS 0x%x not carried out (EINVFN)\n", fn);
	}
}

int32_t gemdos_call(uint32_t sp)
{
	int fn = (int)rd16(sp);
	char g[256], g2[256], p[4096], p2[4096];
	FILE *f;
	int r;

	switch (fn) {
	case 0x02:					/* Cconout */
		fputc((int)rd16(sp + 2), stderr);
		return 0;
	case 0x09:					/* Cconws */
		guest_str(rd32(sp + 2), g, sizeof g);
		fputs(g, stderr);
		return 0;
	case 0x01: case 0x06: case 0x07: case 0x08:	/* console input: none */
	case 0x0b:
		return 0;
	case 0x0e:					/* Dsetdrv */
		return 1 << 2;
	case 0x19:					/* Dgetdrv */
		return 2;
	case 0x1a:					/* Fsetdta */
		s_dta = rd32(sp + 2);
		return 0;
	case 0x2f:					/* Fgetdta */
		return (int32_t)s_dta;
	case 0x2a: {					/* Tgetdate */
		time_t t = time(NULL); struct tm *tm = localtime(&t);
		return (tm->tm_year - 80) << 9 | (tm->tm_mon + 1) << 5 | tm->tm_mday;
	}
	case 0x2c: {					/* Tgettime */
		time_t t = time(NULL); struct tm *tm = localtime(&t);
		return tm->tm_hour << 11 | tm->tm_min << 5 | tm->tm_sec / 2;
	}
	case 0x2b: case 0x2d:				/* Tsetdate, Tsettime */
		return 0;
	case 0x30:					/* Sversion */
		return 0x3000;
	case 0x36: {					/* Dfree */
		uint32_t b = rd32(sp + 2);
		wr32(b, 1u << 20); wr32(b + 4, 1u << 21); wr32(b + 8, 512); wr32(b + 12, 2);
		return 0;
	}
	case 0x39:					/* Dcreate */
		guest_str(rd32(sp + 2), g, sizeof g);
		if ((r = host_path(g, p, sizeof p)) != 0) return r;
		return mkdir(p, 0777) == 0 ? 0 : errno_to_gemdos(errno, 1);
	case 0x3a:					/* Ddelete */
		guest_str(rd32(sp + 2), g, sizeof g);
		if ((r = host_path(g, p, sizeof p)) != 0) return r;
		return rmdir(p) == 0 ? 0 : errno_to_gemdos(errno, 1);
	case 0x3b: {					/* Dsetpath */
		struct stat st;
		guest_str(rd32(sp + 2), g, sizeof g);
		if ((r = host_path(g, p, sizeof p)) != 0) return r;
		if (stat(p, &st) != 0 || !S_ISDIR(st.st_mode)) return EPTHNF;
		{
			const char *q = g[0] && g[1] == ':' ? g + 2 : g;
			if (q[0] == '\\') snprintf(s_cwd, sizeof s_cwd, "%s", q);
			else if (*q) {
				size_t l = strlen(s_cwd);
				snprintf(s_cwd + l, sizeof s_cwd - l, "%s%s", (l && s_cwd[l - 1] == '\\') ? "" : "\\", q);
			}
		}
		return 0;
	}
	case 0x47: {					/* Dgetpath */
		uint32_t b = rd32(sp + 2);
		size_t i, l = strlen(s_cwd);
		const char *q = s_cwd;
		if (l == 1) l = 0, q = "";		/* the root is "" */
		for (i = 0; i < l; i++) wr8(b + (uint32_t)i, (uint32_t)q[i]);
		wr8(b + (uint32_t)l, 0);
		return 0;
	}
	case 0x3c:					/* Fcreate */
		return f_open(rd32(sp + 2), 2, 1);
	case 0x3d:					/* Fopen */
		return f_open(rd32(sp + 2), (int)rd16(sp + 6), 0);
	case 0x3e: {					/* Fclose */
		int h = (int)(int16_t)rd16(sp + 2);
		if (h >= 0 && h < HBASE) return 0;
		if ((f = file_of(h)) == NULL) return EIHNDL;
		fclose(f);
		s_files[h - HBASE] = NULL;
		return 0;
	}
	case 0x3f: {					/* Fread */
		int h = (int)(int16_t)rd16(sp + 2);
		uint32_t n = rd32(sp + 4), b = rd32(sp + 8);
		if ((f = file_of(h)) == NULL) return h >= 0 && h < HBASE ? 0 : EIHNDL;
		if (!in_ram(b, n)) return ENSMEM;
#ifdef __DOS__
		{	/* in pieces, keeping the sound card fed between them: a
			 * big file on a slow disk takes longer than the ring plays */
			uint32_t done = 0, k, got;

			while (done < n) {
				k = n - done > 4096u ? 4096u : n - done;
				got = (uint32_t)fread(g_ram + b + done, 1, k, f);
				done += got;
				audio_poll();
				midi_pump();
				if (got < k)
					break;
			}
			return (int32_t)done;
		}
#else
		return (int32_t)fread(g_ram + b, 1, n, f);
#endif
	}
	case 0x40: {					/* Fwrite */
		int h = (int)(int16_t)rd16(sp + 2);
		uint32_t n = rd32(sp + 4), b = rd32(sp + 8);
		if (!in_ram(b, n)) return ENSMEM;
		if (h == 1 || h == 2) { fwrite(g_ram + b, 1, n, stderr); return (int32_t)n; }
		if ((f = file_of(h)) == NULL) return h >= 0 && h < HBASE ? (int32_t)n : EIHNDL;
		n = (uint32_t)fwrite(g_ram + b, 1, n, f);
		fflush(f);
		return (int32_t)n;
	}
	case 0x41:					/* Fdelete */
		guest_str(rd32(sp + 2), g, sizeof g);
		if (getenv("UAVM_FTRACE") != NULL)
			fprintf(stderr, "uavm: Fdelete\n");
		if ((r = host_path(g, p, sizeof p)) != 0) return r;
		return unlink(p) == 0 ? 0 : errno_to_gemdos(errno, 0);
	case 0x42: {					/* Fseek */
		int32_t off = (int32_t)rd32(sp + 2);
		int h = (int)(int16_t)rd16(sp + 6), m = (int)rd16(sp + 8);
		long pos;
		if ((f = file_of(h)) == NULL) return EIHNDL;
		if (fseek(f, off, m == 0 ? SEEK_SET : m == 1 ? SEEK_CUR : SEEK_END) != 0)
			return -64;			/* ERANGE */
		pos = ftell(f);
		return (int32_t)pos;
	}
	case 0x43: {					/* Fattrib */
		struct stat st;
		guest_str(rd32(sp + 2), g, sizeof g);
		if ((r = host_path(g, p, sizeof p)) != 0) return r;
		if (stat(p, &st) != 0) return EFILNF;
		return S_ISDIR(st.st_mode) ? 0x10 : 0;
	}
	case 0x44:					/* Mxalloc */
	case 0x48: {					/* Malloc */
		uint32_t n = rd32(sp + 2);
		if (n == 0xffffffffu) return (int32_t)mem_largest_free();
		return (int32_t)m_alloc(n);
	}
	case 0x49:					/* Mfree */
		return m_free(rd32(sp + 2));
	case 0x4a:					/* Mshrink */
		return m_shrink(rd32(sp + 4), rd32(sp + 8));
	case 0x4e:					/* Fsfirst */
		return f_sfirst(rd32(sp + 2), (int)rd16(sp + 6));
	case 0x4f:					/* Fsnext */
		return f_snext();
	case 0x56:					/* Frename */
		guest_str(rd32(sp + 4), g, sizeof g);
		guest_str(rd32(sp + 8), g2, sizeof g2);
		if ((r = host_path(g, p, sizeof p)) != 0) return r;
		if ((r = host_path(g2, p2, sizeof p2)) != 0) return r;
		return rename(p, p2) == 0 ? 0 : errno_to_gemdos(errno, 0);
	case 0x57:					/* Fdatime */
		return 0;
	default:
		once_gemdos(fn);
		return EINVFN;
	}
}
