/* The File Manager side of the Mac file shim (ADR-0028; see macfs.h). */
#ifdef FRUA_MAC

#include <string.h>
#include <Multiverse.h>

#include "macfs.h"

/* DirCreate is HFSDispatch selector 6; the Multiversal Interfaces lack it. */
#pragma parameter __D0 mfs_PBDirCreateSync(__A0)
static pascal OSErr mfs_PBDirCreateSync(HParmBlkPtr pb) M68K_INLINE(0x7006, 0xA260);

/* The application's folder, as the Finder left it at launch. */
static short s_vref;
static long  s_dir;
static int   s_home;

static void home(void)
{
	WDPBRec pb;

	if (s_home)
		return;
	s_home = 1;
	memset(&pb, 0, sizeof pb);
	if (PBHGetVolSync(&pb) == noErr) {
		s_vref = pb.ioWDVRefNum;
		s_dir  = pb.ioWDDirID;
	}
}

static unsigned char lc(unsigned char c)
{
	return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + 32) : c;
}

/* An HFS disk folds case, but BasiliskII's shared folder is the host's
 * file system and may not: when `name` is not in folder `dir` as spelt,
 * take the entry that matches it with case ignored (rewriting `name`).
 * 1 if one did. */
static int respell(long dir, unsigned char *name)
{
	CInfoPBRec pb;
	Str255 e;
	short i;

	for (i = 1; ; i++) {
		int k;

		memset(&pb, 0, sizeof pb);
		e[0] = 0;
		pb.hFileInfo.ioNamePtr = e;
		pb.hFileInfo.ioVRefNum = s_vref;
		pb.hFileInfo.ioFDirIndex = i;
		pb.hFileInfo.ioDirID = dir;
		if (PBGetCatInfoSync(&pb) != noErr)
			return 0;
		if (e[0] != name[0])
			continue;
		for (k = 1; k <= e[0] && lc(e[k]) == lc(name[k]); k++)
			;
		if (k > e[0]) {
			memcpy(name, e, (size_t)e[0] + 1);
			return 1;
		}
	}
}

/* Whether folder `dir` holds `name` as spelt (a file or a folder). */
static int exists(long dir, const unsigned char *name)
{
	CInfoPBRec pb;
	Str255 n;

	memcpy(n, name, (size_t)name[0] + 1);
	memset(&pb, 0, sizeof pb);
	pb.hFileInfo.ioNamePtr = n;
	pb.hFileInfo.ioVRefNum = s_vref;
	pb.hFileInfo.ioDirID = dir;
	return PBGetCatInfoSync(&pb) == noErr;
}

/* The folder `dir` (a directory ID on s_vref) holds folder `name`: its ID. */
static OSErr folder_in(long dir, const unsigned char *name, long *out)
{
	CInfoPBRec pb;
	Str255 n;

	memcpy(n, name, (size_t)name[0] + 1);
	if (!exists(dir, n))
		(void)respell(dir, n);
	memset(&pb, 0, sizeof pb);
	pb.dirInfo.ioNamePtr = n;
	pb.dirInfo.ioVRefNum = s_vref;
	pb.dirInfo.ioDrDirID = dir;
	if (PBGetCatInfoSync(&pb) != noErr || !(pb.dirInfo.ioFlAttrib & 0x10))
		return fnfErr;
	*out = pb.dirInfo.ioDrDirID;
	return noErr;
}

/* A partial path -> the directory ID of its folder and its last name.
 * Every folder is looked up by name in its parent: partial paths in the
 * File Manager calls themselves are not taken by every file system
 * (BasiliskII's shared folder refuses them). With all_folders the last
 * name is a folder too and *dir is IT (the leaf comes back empty). */
static OSErr resolve(const char *path, long *dir, Str255 leaf, int all_folders)
{
	long d;
	int i = 0;

	home();
	d = s_dir;
	leaf[0] = 0;
	while (path[i] == ':')
		i++;
	for (;;) {
		int n = 0;

		while (path[i] != '\0' && path[i] != ':' && n < 255)
			leaf[1 + n++] = (unsigned char)path[i++];
		leaf[0] = (unsigned char)n;
		if (path[i] == ':' || (all_folders && n > 0)) {
			OSErr e;

			if (n == 0) {
				i++;
				continue;
			}
			e = folder_in(d, leaf, &d);
			if (e != noErr)
				return e;
			leaf[0] = 0;
			if (path[i] == ':')
				i++;
			if (path[i] == '\0')
				break;
			continue;
		}
		break;
	}
	if (leaf[0] > 0 && !exists(d, leaf))
		(void)respell(d, leaf);	/* unmatched: kept as spelt (Create) */
	*dir = d;
	return noErr;
}

short mfs_open(const char *path, short *ref)
{
	Str255 p;
	long d;
	OSErr e = resolve(path, &d, p, 0);

	if (e != noErr)
		return e;
	e = HOpenDF(s_vref, d, p, fsRdWrPerm, ref);
	if (e == permErr || e == wPrErr || e == vLckdErr || e == -5000)	/* afpAccessDenied */
		e = HOpenDF(s_vref, d, p, fsRdPerm, ref);
	return e;
}

short mfs_close(short ref) { return FSClose(ref); }
short mfs_read(short ref, long *count, void *buf) { return FSRead(ref, count, buf); }
short mfs_write(short ref, long *count, const void *buf) { return FSWrite(ref, count, (Ptr)buf); }
short mfs_getpos(short ref, long *pos) { return GetFPos(ref, pos); }
short mfs_setpos(short ref, short mode, long off) { return SetFPos(ref, mode, off); }
short mfs_geteof(short ref, long *eof) { return GetEOF(ref, eof); }
short mfs_seteof(short ref, long eof) { return SetEOF(ref, eof); }

short mfs_create(const char *path, unsigned long creator, unsigned long type)
{
	Str255 p;
	long d;
	OSErr e = resolve(path, &d, p, 0);

	return e != noErr ? e : HCreate(s_vref, d, p, creator, type);
}

short mfs_delete(const char *path)
{
	Str255 p;
	long d;
	OSErr e = resolve(path, &d, p, 0);

	return e != noErr ? e : HDelete(s_vref, d, p);
}

short mfs_mkdir(const char *path)
{
	Str255 p;
	HParamBlockRec pb;
	long d;
	OSErr e = resolve(path, &d, p, 0);

	if (e != noErr)
		return e;
	memset(&pb, 0, sizeof pb);
	pb.fileParam.ioNamePtr = p;
	pb.fileParam.ioVRefNum = s_vref;
	pb.fileParam.ioDirID = d;
	return mfs_PBDirCreateSync(&pb);
}

static short finfo_pb(const char *path, HParamBlockRec *pb, Str255 p, long *d)
{
	OSErr e = resolve(path, d, p, 0);

	if (e != noErr)
		return e;
	memset(pb, 0, sizeof *pb);
	pb->fileParam.ioNamePtr = p;
	pb->fileParam.ioVRefNum = s_vref;
	pb->fileParam.ioDirID = *d;
	return PBHGetFInfoSync(pb);
}

short mfs_getfinfo(const char *path, unsigned long *type,
                   unsigned long *creator, unsigned short *flags)
{
	HParamBlockRec pb;
	Str255 p;
	long d;
	OSErr e = finfo_pb(path, &pb, p, &d);

	if (e != noErr)
		return e;
	if (type)    *type    = pb.fileParam.ioFlFndrInfo.fdType;
	if (creator) *creator = pb.fileParam.ioFlFndrInfo.fdCreator;
	if (flags)   *flags   = pb.fileParam.ioFlFndrInfo.fdFlags;
	return noErr;
}

short mfs_setfinfo(const char *path, unsigned long type,
                   unsigned long creator, unsigned short flags)
{
	HParamBlockRec pb;
	Str255 p;
	long d;
	OSErr e = finfo_pb(path, &pb, p, &d);

	if (e != noErr)
		return e;
	pb.fileParam.ioFlFndrInfo.fdType    = type;
	pb.fileParam.ioFlFndrInfo.fdCreator = creator;
	pb.fileParam.ioFlFndrInfo.fdFlags   = flags;
	pb.fileParam.ioDirID = d;
	return PBHSetFInfoSync(&pb);
}

long mfs_free_bytes(void)
{
	HParamBlockRec pb;
	unsigned long b;

	home();
	memset(&pb, 0, sizeof pb);
	pb.volumeParam.ioVRefNum = s_vref;
	if (PBHGetVInfoSync(&pb) != noErr)
		return 0;
	b = (unsigned long)pb.volumeParam.ioVFrBlk * (unsigned long)pb.volumeParam.ioVAlBlkSiz;
	return b > 0x7FFFFFFFUL ? 0x7FFFFFFFL : (long)b;
}

/* The folder being listed: found once per name, not per entry. */
static char s_list_dir[256];
static long s_list_id;
static int  s_list_ok;

int mfs_list(const char *dir, int index, char *name, int max, int *is_dir)
{
	CInfoPBRec pb;
	Str255 out;
	int n;

	if (index == 1 || strcmp(dir, s_list_dir) != 0) {
		strncpy(s_list_dir, dir, sizeof s_list_dir - 1);
		s_list_dir[sizeof s_list_dir - 1] = '\0';
		s_list_ok = resolve(dir, &s_list_id, out, 1) == noErr;
	}
	if (!s_list_ok)
		return 0;
	memset(&pb, 0, sizeof pb);
	out[0] = 0;
	pb.hFileInfo.ioNamePtr = out;
	pb.hFileInfo.ioVRefNum = s_vref;
	pb.hFileInfo.ioFDirIndex = (short)index;
	pb.hFileInfo.ioDirID = s_list_id;
	if (PBGetCatInfoSync(&pb) != noErr)
		return 0;
	n = out[0] < max - 1 ? out[0] : max - 1;
	memcpy(name, out + 1, (size_t)n);
	name[n] = '\0';
	if (is_dir)
		*is_dir = (pb.hFileInfo.ioFlAttrib & 0x10) != 0;
	return 1;
}

#endif /* FRUA_MAC */
