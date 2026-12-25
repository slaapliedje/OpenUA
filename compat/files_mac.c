/*
 * File Manager shim — the Mac itself (ADR-0028). files.c (GEMDOS),
 * files_amiga.c and files_unix.c are this file's twins: the engine's
 * paths are kept to the design folder ("<name>.DSN:<file>") and the
 * name, as on every port, and handed to the real File Manager through
 * platform/mac/mfs_mac.c (this file may not include Apple's headers).
 * HFS folds case, so nothing is resolved by hand; '\' (the DOS/TOS
 * spelling the engine also uses, "HEIRS.DSN\SavGam*.csv") becomes ':'.
 */
#ifdef FRUA_MAC

#include <string.h>

#include "files.h"
#include "../platform/mac/macfs.h"

static char fa_lc(unsigned char c)
{
	return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : (char)c;
}

static int fa_folder_is_dsn(ConstStr255Param p, int start, int end)
{
	int s = end - 4;
	if (end - start < 4)
		return 0;
	return fa_lc(p[s]) == '.' && fa_lc(p[s + 1]) == 'd'
	    && fa_lc(p[s + 2]) == 's' && fa_lc(p[s + 3]) == 'n';
}

/* A C path with '\' or '/' as separators -> a Mac partial path. */
static void c_to_mac(const char *in, char *out, int max)
{
	int i, j = 0, sep = 0;

	for (i = 0; in[i] != '\0'; i++)
		if (in[i] == '\\' || in[i] == '/' || in[i] == ':')
			sep = 1;
	if (sep && in[0] != ':' && j < max - 1)
		out[j++] = ':';
	for (i = 0; in[i] != '\0' && j < max - 1; i++)
		out[j++] = (in[i] == '\\' || in[i] == '/') ? ':' : in[i];
	out[j] = '\0';
}

/* Mac path (Pascal string) -> the partial path, keeping only a design
 * folder before the name, as the other ports do. */
static void mac_path_to_c(ConstStr255Param p, char *out, int max)
{
	char tmp[256];
	int len = p ? p[0] : 0;
	int lastcolon = 0, prevcolon = 0;
	int i, j, fstart;

	for (i = len; i >= 1; i--)
		if (p[i] == ':') { lastcolon = i; break; }
	for (i = lastcolon - 1; i >= 1; i--)
		if (p[i] == ':') { prevcolon = i; break; }
	fstart = prevcolon + 1;

	j = 0;
	if (lastcolon && fa_folder_is_dsn(p, fstart, lastcolon)) {
		for (i = fstart; i < lastcolon && j < (int)sizeof tmp - 1; i++)
			tmp[j++] = (char)p[i];
		if (j < (int)sizeof tmp - 1)
			tmp[j++] = '\\';
	}
	for (i = (lastcolon ? lastcolon + 1 : 1); i <= len && j < (int)sizeof tmp - 1; i++)
		tmp[j++] = (char)p[i];
	tmp[j] = '\0';
	c_to_mac(tmp, out, max);
}

OSErr FSOpen(ConstStr255Param fileName, short vRefNum, short *refNum)
{
	char path[256];

	(void)vRefNum;
	if (refNum == NULL)
		return paramErr;
	mac_path_to_c(fileName, path, sizeof path);
#ifdef FRUA_FILETRACE
	{
		extern void dbg_file_str(const char *, const char *);
		extern void dbg_file_num(const char *, long);
		OSErr e = mfs_open(path, refNum);
		dbg_file_str("ft: open ", path);
		dbg_file_num("ft: -> ", e);
		return e;
	}
#else
	return mfs_open(path, refNum);
#endif
}

OSErr FSClose(short refNum)                         { return mfs_close(refNum); }
OSErr GetFPos(short refNum, long *filePos)          { return filePos ? mfs_getpos(refNum, filePos) : paramErr; }
OSErr GetEOF(short refNum, long *logEOF)            { return logEOF ? mfs_geteof(refNum, logEOF) : paramErr; }
OSErr SetEOF(short refNum, long logEOF)             { return mfs_seteof(refNum, logEOF); }

OSErr FSRead(short refNum, long *count, void *buffPtr)
{
	if (count == NULL || buffPtr == NULL)
		return paramErr;
	return mfs_read(refNum, count, buffPtr);
}

OSErr FSWrite(short refNum, long *count, const void *buffPtr)
{
	if (count == NULL || buffPtr == NULL)
		return paramErr;
	return mfs_write(refNum, count, buffPtr);
}

OSErr SetFPos(short refNum, short posMode, long posOff)
{
	if (posMode == fsAtMark)
		return noErr;
	return mfs_setpos(refNum, posMode, posOff);
}

OSErr Create(ConstStr255Param fileName, short vRefNum, OSType creator, OSType fileType)
{
	char path[256];

	(void)vRefNum;
	mac_path_to_c(fileName, path, sizeof path);
	return mfs_create(path, creator, fileType);
}

OSErr FSDelete(ConstStr255Param fileName, short vRefNum)
{
	char path[256];

	(void)vRefNum;
	mac_path_to_c(fileName, path, sizeof path);
	return mfs_delete(path);
}

OSErr DirCreate(short vRefNum, long parentDirID, ConstStr255Param directoryName, long *createdDirID)
{
	char path[256];

	(void)vRefNum; (void)parentDirID;
	if (createdDirID)
		*createdDirID = 0;
	mac_path_to_c(directoryName, path, sizeof path);
	return mfs_mkdir(path);
}

/* Finder info is real here. */
OSErr GetFInfo(ConstStr255Param fileName, short vRefNum, FInfo *fndrInfo)
{
	char path[256];
	unsigned long t, c;
	unsigned short f;
	OSErr e;

	(void)vRefNum;
	if (fndrInfo == NULL)
		return paramErr;
	memset(fndrInfo, 0, sizeof *fndrInfo);
	mac_path_to_c(fileName, path, sizeof path);
	e = mfs_getfinfo(path, &t, &c, &f);
	if (e != noErr)
		return e;
	fndrInfo->fdType = t;
	fndrInfo->fdCreator = c;
	fndrInfo->fdFlags = f;
	return noErr;
}

OSErr SetFInfo(ConstStr255Param fileName, short vRefNum, const FInfo *fndrInfo)
{
	char path[256];

	(void)vRefNum;
	if (fndrInfo == NULL)
		return paramErr;
	mac_path_to_c(fileName, path, sizeof path);
	return mfs_setfinfo(path, fndrInfo->fdType, fndrInfo->fdCreator, fndrInfo->fdFlags);
}

OSErr GetVol(unsigned char *volName, short *vRefNum)
{
	if (volName) volName[0] = 0;
	if (vRefNum) *vRefNum = 0;
	return noErr;
}

OSErr GetVInfo(ConstStr255Param volName, short *vRefNum, long *freeBytes)
{
	(void)volName;
	if (vRefNum) *vRefNum = 0;
	if (freeBytes) *freeBytes = mfs_free_bytes();
	return noErr;
}

OSErr SetVol(ConstStr255Param volName, short vRefNum) { (void)volName; (void)vRefNum; return noErr; }
OSErr FlushVol(ConstStr255Param volName, short vRefNum) { (void)volName; (void)vRefNum; return noErr; }

/* --- directory enumeration: the GEMDOS Fsfirst dialect over catalog
 * indexing (case-insensitive '*'/'?', attr 0x10 lets folders match). */

static char s_scan_dir[192];
static char s_scan_pat[64];
static int  s_scan_attr, s_scan_index, s_scan_isdir, s_scan_on;

static int glob_match(const char *pat, const char *name)
{
	while (*pat != '\0') {
		if (*pat == '*') {
			while (*pat == '*')
				pat++;
			if (*pat == '\0')
				return 1;
			for (; *name != '\0'; name++)
				if (glob_match(pat, name))
					return 1;
			return 0;
		}
		if (*name == '\0')
			return 0;
		if (*pat != '?'
		    && fa_lc((unsigned char)*pat) != fa_lc((unsigned char)*name))
			return 0;
		pat++;
		name++;
	}
	return *name == '\0';
}

static int scan_next_match(char *out, int max)
{
	char name[64];
	int is_dir, j;

	while (s_scan_on && mfs_list(s_scan_dir, ++s_scan_index, name, sizeof name, &is_dir)) {
		if (!glob_match(s_scan_pat, name))
			continue;
		if (is_dir && !(s_scan_attr & 0x10))
			continue;
		for (j = 0; j < max - 1 && name[j]; j++)
			out[j] = name[j];
		out[j] = '\0';
		s_scan_isdir = is_dir;
		return 1;
	}
	s_scan_on = 0;
	return 0;
}

int files_find_first_attr(const char *pattern, int attr, char *out, int max)
{
	char dir[160];
	const char *name;
	int i, cut = -1;

	if (pattern == NULL || out == NULL || max < 1)
		return 0;
	for (i = 0; pattern[i] != '\0'; i++)
		if (pattern[i] == '\\' || pattern[i] == '/')
			cut = i;
	if (cut >= 0) {
		int n = cut < (int)sizeof dir - 1 ? cut : (int)sizeof dir - 1;
		memcpy(dir, pattern, (size_t)n);
		dir[n] = '\0';
		c_to_mac(dir, s_scan_dir, sizeof s_scan_dir);
		if (s_scan_dir[0] != ':') {		/* a lone folder: ":NAME" */
			memmove(s_scan_dir + 1, s_scan_dir, strlen(s_scan_dir) + 1);
			s_scan_dir[0] = ':';
		}
		name = pattern + cut + 1;
	} else {
		s_scan_dir[0] = '\0';
		name = pattern;
	}
	strncpy(s_scan_pat, name, sizeof s_scan_pat - 1);
	s_scan_pat[sizeof s_scan_pat - 1] = '\0';
	s_scan_attr = attr;
	s_scan_index = 0;
	s_scan_isdir = 0;
	s_scan_on = 1;
	return scan_next_match(out, max);
}

int files_find_first(const char *pattern, char *out, int max)
{
	return files_find_first_attr(pattern, 0, out, max);
}

int files_find_is_dir(void)
{
	return s_scan_isdir;
}

int files_find_next(char *out, int max)
{
	if (out == NULL || max < 1 || !s_scan_on)
		return 0;
	return scan_next_match(out, max);
}

#endif /* FRUA_MAC */
