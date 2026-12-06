/*
 * gbview_host.c — drive src/engine/gbview.c from files, for
 * tests/test_gbview.py:
 *
 *     gbview_host FOLDER GEO MAP A,B,C X,Y,D SKY HOUR [X,Y,D ...]
 *
 * loads GEO<GEO>.DAX block MAP, WALLDEF<GEO>/8X8D<GEO> for LOAD_PIECES
 * A,B,C (255 none) as tools/gbdaxwall.py does, SKY.DAX, and prints each
 * view as 88 * 88 hex digits on a line (or "ERR why"). A folder holding
 * DKK.CFG is Death Knights: A alone, from the files its block names, and
 * SKYGRND.DAX.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/engine/gbdax.h"
#include "../src/engine/gbview.h"

static unsigned char g_planes[1026];
static const int k_dkk_file[8] = { 0, 1, 4, 2, 2, 3, 3, 5 };  /* Load8x8D */
static gbv1_art g_art;

static unsigned char *slurp(const char *dir, const char *name, long *len)
{
	char path[1024];
	FILE *f;
	unsigned char *b;

	snprintf(path, sizeof path, "%s/%s", dir, name);
	f = fopen(path, "rb");
	if (f == NULL)
		return NULL;
	fseek(f, 0, SEEK_END);
	*len = ftell(f);
	fseek(f, 0, SEEK_SET);
	b = malloc((size_t)*len);
	if (b == NULL || fread(b, 1, (size_t)*len, f) != (size_t)*len) {
		fclose(f);
		free(b);
		return NULL;
	}
	fclose(f);
	return b;
}

static long block(const char *dir, const char *name, int id,
                  unsigned char *out, long max)
{
	long len, n;
	unsigned char *d = slurp(dir, name, &len);

	if (d == NULL)
		return -1;
	n = gbdax_block(d, len, id, out, max);
	free(d);
	return n;
}

static unsigned wall(void *ctx, int x, int y, int d)
{
	const unsigned char *p = g_planes + 2;
	int i;

	(void)ctx;
	x &= 15;
	y &= 15;
	i = y * 16 + x;
	switch (d) {
	case 0: return p[i] >> 4;
	case 2: return p[i] & 15;
	case 4: return p[256 + i] >> 4;
	default: return p[256 + i] & 15;
	}
}

int main(int argc, char **argv)
{
	static unsigned char buf[16384], out[GBV1_SIDE * GBV1_SIDE];
	char name[32];
	int geo, map, set[3], sky, hour, i, k;
	long n;

	if (argc < 8) {
		puts("ERR usage");
		return 1;
	}
	geo = atoi(argv[2]);
	map = atoi(argv[3]);
	if (sscanf(argv[4], "%d,%d,%d", &set[0], &set[1], &set[2]) != 3) {
		puts("ERR sets");
		return 1;
	}
	sky = atoi(argv[6]);
	hour = atoi(argv[7]);
	snprintf(name, sizeof name, "GEO%d.DAX", geo);
	if (block(argv[1], name, map, g_planes, sizeof g_planes) != 1026) {
		puts("ERR geo");
		return 1;
	}
	{
		long len;
		unsigned char *cfg = slurp(argv[1], "DKK.CFG", &len);

		if (cfg != NULL) {
			int f = set[0] >= 1 && set[0] <= 7 ? k_dkk_file[set[0]] : geo;

			free(cfg);
			snprintf(name, sizeof name, "WALLDEF%d.DAX", f);
			n = block(argv[1], name, set[0], buf, sizeof buf);
			if (n <= 0 || gbv1_walldef_dkk(&g_art, buf, n) < 0) {
				puts("ERR walldef");
				return 1;
			}
			snprintf(name, sizeof name, "8X8D%d.DAX", f);
			n = block(argv[1], name, set[0], buf, sizeof buf);
			if (n <= 0 || gbv1_symbols(&g_art, 0, buf, n) < 0) {
				puts("ERR 8x8d");
				return 1;
			}
			for (i = 1; i <= 2; i++) {
				n = block(argv[1], "SKYGRND.DAX", i, buf, sizeof buf);
				if (n > 0)
					gbv1_picture(buf, n, &g_art.sky[i]);
			}
			goto draw;
		}
	}
	snprintf(name, sizeof name, "8X8D%d.DAX", geo);
	n = block(argv[1], name, 203, buf, sizeof buf);
	if (n < 0) {
		strcpy(name, "8X8D1.DAX");
		n = block(argv[1], name, 203, buf, sizeof buf);
	}
	if (n > 0)
		gbv1_symbols(&g_art, 0, buf, n);
	n = block(argv[1], name, 202, buf, sizeof buf);
	if (n > 0)
		gbv1_symbols(&g_art, 4, buf, n);
	for (i = 0; i < 3; i++) {
		int cnt, b;

		if (set[i] == 255 || g_art.have[i])
			continue;
		snprintf(name, sizeof name, "WALLDEF%d.DAX", geo);
		n = block(argv[1], name, set[i], buf, sizeof buf);
		cnt = n > 0 ? gbv1_walldef(&g_art, i + 1, buf, n) : -1;
		if (cnt < 0) {
			puts("ERR walldef");
			return 1;
		}
		snprintf(name, sizeof name, "8X8D%d.DAX", geo);
		for (b = 0; b < cnt; b++) {
			int tid = cnt > 1 ? set[i] * 10 + b + 1 : set[i];

			n = block(argv[1], name, tid, buf, sizeof buf);
			if (n < 0 || gbv1_symbols(&g_art, i + 1 + b, buf, n) < 0) {
				puts("ERR 8x8d");
				return 1;
			}
		}
	}
	for (i = 0; i < 3; i++) {
		n = block(argv[1], "SKY.DAX", 250 + i, buf, sizeof buf);
		if (n > 0)
			gbv1_picture(buf, n, &g_art.sky[i]);
	}
draw:
	for (k = 5; k < argc; k++) {
		int x, y, d;
		char f;

		if (k == 6 || k == 7)
			continue;
		if (sscanf(argv[k], "%d,%d,%c", &x, &y, &f) != 3) {
			puts("ERR at");
			return 1;
		}
		d = f == 'N' ? 0 : f == 'E' ? 2 : f == 'S' ? 4 : 6;
		gbv1_draw(&g_art, wall, NULL, x, y, d, sky,
		          g_planes[2 + 512 + (y & 15) * 16 + (x & 15)] < 0x80, hour, out);
		for (i = 0; i < GBV1_SIDE * GBV1_SIDE; i++)
			printf("%x", out[i]);
		putchar('\n');
	}
	return 0;
}
