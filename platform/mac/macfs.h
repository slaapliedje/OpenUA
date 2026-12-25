/*
 * The Mac File Manager, for compat/files_mac.c (ADR-0028). compat/ may not
 * include Apple's headers (its own Toolbox names would meet the real
 * ones), so platform/mac/mfs_mac.c does the File Manager calls and this is
 * the plain C between them. Paths are C strings, Mac partial paths
 * relative to the application's folder (":HEIRS.DSN:FILE" or "FILE").
 * Results are Mac OSErr numbers, which the shim's names match.
 */
#ifndef PLATFORM_MAC_MACFS_H
#define PLATFORM_MAC_MACFS_H

short mfs_open(const char *path, short *ref);
short mfs_close(short ref);
short mfs_read(short ref, long *count, void *buf);
short mfs_write(short ref, long *count, const void *buf);
short mfs_getpos(short ref, long *pos);
short mfs_setpos(short ref, short mode, long off);
short mfs_geteof(short ref, long *eof);
short mfs_seteof(short ref, long eof);
short mfs_create(const char *path, unsigned long creator, unsigned long type);
short mfs_delete(const char *path);
short mfs_mkdir(const char *path);
short mfs_getfinfo(const char *path, unsigned long *type,
                   unsigned long *creator, unsigned short *flags);
short mfs_setfinfo(const char *path, unsigned long type,
                   unsigned long creator, unsigned short flags);
long  mfs_free_bytes(void);
/* Entry `index` (from 1) of folder `dir` ("" = the application's): its name
 * into `name`, *is_dir set. 0 past the last entry. */
int   mfs_list(const char *dir, int index, char *name, int max, int *is_dir);

#endif
