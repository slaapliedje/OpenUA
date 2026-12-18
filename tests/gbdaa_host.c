/*
 * gbdaa_host.c — a host-side driver for src/engine/gbdaa.c, used only by
 * tests/test_gbdaa_c.py. Not part of any engine build.
 *
 *   gbdaa_host blocks FILE.DAA OUTDIR    each id's block (its first in the
 *                                        table) unpacked to OUTDIR/<id>
 *   gbdaa_host pic|sprite|big BLOCK OUT  gbdaa_picture / gbdaa_bigpicture
 *
 * Prints the ids or the size, or "ERR <code>".
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/engine/gbdaa.h"

static unsigned char d[1 << 20], o[1 << 18];

int main(int argc, char **argv)
{
	FILE *fh;
	long  n;

	if (argc != 4)
		return 2;
	if ((fh = fopen(argv[2], "rb")) == NULL)
		return 2;
	n = (long)fread(d, 1, sizeof d, fh);
	fclose(fh);
	if (strcmp(argv[1], "blocks") == 0) {
		static gbdaa_ent e[512];
		char  seen[256], path[1024];
		int   c = gbdaa_table(d, n, n, e, 512), i;

		if (c < 0) {
			printf("ERR %d\n", c);
			return 0;
		}
		memset(seen, 0, sizeof seen);
		for (i = 0; i < c; i++) {
			long u;

			if (seen[e[i].id])
				continue;
			u = gbdaa_unpack(&e[i], d + e[i].off, o, (long)sizeof o);
			if (u < 0)
				continue;
			seen[e[i].id] = 1;
			snprintf(path, sizeof path, "%s/%d", argv[3], e[i].id);
			if ((fh = fopen(path, "wb")) == NULL)
				return 2;
			fwrite(o, 1, (size_t)u, fh);
			fclose(fh);
			printf("%d ", e[i].id);
		}
		printf("\n");
		return 0;
	}
	if (strcmp(argv[1], "big") == 0)
		n = gbdaa_bigpicture(d, n, o, (long)sizeof o);
	else
		n = gbdaa_picture(d, n, strcmp(argv[1], "sprite") == 0, o, (long)sizeof o);
	if (n < 0) {
		printf("ERR %ld\n", n);
		return 0;
	}
	if ((fh = fopen(argv[3], "wb")) == NULL)
		return 2;
	fwrite(o, 1, (size_t)n, fh);
	fclose(fh);
	printf("%ld\n", n);
	return 0;
}
