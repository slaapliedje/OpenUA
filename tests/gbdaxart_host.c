/*
 * gbdaxart_host.c — a host-side driver for src/engine/gbdaxart.c (with
 * gbdax.c), used only by tests/test_gbdaxart.py. Not part of any engine
 * build.
 *
 *   gbdaxart_host <OUT> <shift> <file.DAX>...      (shift -1: sprites)
 *
 * writes the picture library of every block of the archives in their order
 * (an id seen before is left out), as the engine
 * assembles it: gbda_head, then each gbda_picture. Prints its size or
 * "ERR <code> <id>".
 *
 *   gbdaxart_host <OUT> combat <file.DAX> <TEMPLATE>
 *
 * writes gbda_combat of the archive's block 1 over the template set.
 *   gbdaxart_host <OUT> dungeon <DUNGCOM.DAX> <WILDSET> [RANDCOM.DAX]
 * writes a dungeon floor over a wilderness set (gbdaxart.dungeon_set).
 *
 *   gbdaxart_host <OUT> icons <file.DAX>
 *
 * writes the icon library of the archive's blocks in id order: the ones
 * gbda_icon reads, gbda_icon_head first.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/engine/gbdax.h"
#include "../src/engine/gbdaxart.h"

static unsigned char d[8][1 << 18];
static long          dl[8];

int main(int argc, char **argv)
{
	static unsigned char blk[1 << 16], pic[1 << 18], head[4096];
	unsigned id[256], n = 0, k, shift;
	long     size[256], total;
	int      f, nf = argc - 3, i, j, sprite;
	FILE    *o, *fh;

	if ((argc == 5 || argc == 6) && strcmp(argv[2], "combat") == 0) {
		static unsigned char t[1 << 18], out[1 << 18];
		long tl, bl, m;

		if ((fh = fopen(argv[3], "rb")) == NULL)
			return 2;
		dl[0] = (long)fread(d[0], 1, sizeof d[0], fh);
		fclose(fh);
		if ((fh = fopen(argv[4], "rb")) == NULL)
			return 2;
		tl = (long)fread(t, 1, sizeof t, fh);
		fclose(fh);
		bl = gbdax_block(d[0], dl[0], 1, blk, (long)sizeof blk);
		if (argc == 6) {    /* Champions': WILDCOM, then RANDCOM (argv[5]) */
			static unsigned char mid[1 << 18];

			m = gbda_combat(blk, bl, t, tl, gbda_cok_wild,
			                GBDA_COK_WILD_N, mid, (long)sizeof mid);
			if (m > 0) {
				if ((fh = fopen(argv[5], "rb")) == NULL)
					return 2;
				dl[1] = (long)fread(d[1], 1, sizeof d[1], fh);
				fclose(fh);
				bl = gbdax_block(d[1], dl[1], 1, blk, (long)sizeof blk);
				m = gbda_combat(blk, bl, mid, m, gbda_cok_rand,
				                GBDA_COK_WILD_N, out, (long)sizeof out);
			}
		} else
			m = gbda_combat(blk, bl, t, tl, NULL, 0, out, (long)sizeof out);
		if (m < 0) {
			printf("ERR %ld 1\n", m);
			return 0;
		}
		if ((o = fopen(argv[1], "wb")) == NULL)
			return 2;
		fwrite(out, 1, (size_t)m, o);
		fclose(o);
		printf("%ld\n", m);
		return 0;
	}
	if ((argc == 5 || argc == 6) && strcmp(argv[2], "dungeon") == 0) {
		/* a dungeon floor over a wilderness set: DUNGCOM, then
		 * Champions' RANDCOM (argv[5]) or Death Knights' furniture */
		static unsigned char t[1 << 18], out[1 << 18];
		long tl, bl, m;

		if ((fh = fopen(argv[3], "rb")) == NULL)
			return 2;
		dl[0] = (long)fread(d[0], 1, sizeof d[0], fh);
		fclose(fh);
		if ((fh = fopen(argv[4], "rb")) == NULL)
			return 2;
		tl = (long)fread(t, 1, sizeof t, fh);
		fclose(fh);
		bl = gbdax_block(d[0], dl[0], 1, blk, (long)sizeof blk);
		m = gbda_combat(blk, bl, t, tl, NULL, 0, out, (long)sizeof out);
		if (m > 0 && argc == 6) {
			if ((fh = fopen(argv[5], "rb")) == NULL)
				return 2;
			dl[1] = (long)fread(d[1], 1, sizeof d[1], fh);
			fclose(fh);
			memcpy(t, out, (size_t)m);
			bl = gbdax_block(d[1], dl[1], 1, blk, (long)sizeof blk);
			m = gbda_combat(blk, bl, t, m, gbda_cok_rand,
			                GBDA_COK_WILD_N, out, (long)sizeof out);
		} else if (m > 0)
			m = gbda_dkk_furniture(out, m);
		if (m < 0) {
			printf("ERR %ld 1\n", m);
			return 0;
		}
		if ((o = fopen(argv[1], "wb")) == NULL)
			return 2;
		fwrite(out, 1, (size_t)m, o);
		fclose(o);
		printf("%ld\n", m);
		return 0;
	}
	if (argc == 4 && strcmp(argv[2], "icons") == 0) {
		static unsigned char out[1 << 16];
		unsigned char ids[256];
		int c, b;

		if ((fh = fopen(argv[3], "rb")) == NULL)
			return 2;
		dl[0] = (long)fread(d[0], 1, sizeof d[0], fh);
		fclose(fh);
		c = gbdax_ids(d[0], dl[0], ids, 256);
		for (b = 0; b < 256; b++) {             /* id order */
			long len, m;

			for (i = 0; i < c && ids[i] != b; i++)
				;
			if (i == c)
				continue;
			len = gbdax_block(d[0], dl[0], b, blk, (long)sizeof blk);
			m = gbda_icon(blk, len, NULL, 0);
			if (m < 0)
				continue;
			id[n] = (unsigned)b;
			size[n++] = m;
		}
		if ((o = fopen(argv[1], "wb")) == NULL)
			return 2;
		total = gbda_icon_head(id, size, n, pic);
		fwrite(pic, 1, (size_t)total, o);
		for (k = 0; k < n; k++) {
			long len = gbdax_block(d[0], dl[0], (int)id[k], blk, (long)sizeof blk);
			long m = gbda_icon(blk, len, out, (long)sizeof out);

			if (m != size[k]) {
				printf("ERR %ld %u\n", m, id[k]);
				fclose(o);
				return 0;
			}
			fwrite(out, 1, (size_t)m, o);
			total += m;
		}
		fclose(o);
		printf("%ld\n", total);
		return 0;
	}
	if (argc < 4 || nf > 8)
		return 2;
	sprite = atoi(argv[2]) < 0;
	shift = sprite ? 0u : (unsigned)atoi(argv[2]);
	for (f = 0; f < nf; f++) {
		if ((fh = fopen(argv[3 + f], "rb")) == NULL)
			return 2;
		dl[f] = (long)fread(d[f], 1, sizeof d[f], fh);
		fclose(fh);
	}
	for (f = 0; f < nf; f++) {              /* archive order, first seen wins */
		unsigned char ids[256];
		int c = gbdax_ids(d[f], dl[f], ids, 256), seen;

		for (i = 0; i < c && i < 256; i++) {
			for (seen = 0, j = 0; j < (int)n; j++)
				if (id[j] == ids[i])
					seen = 1;
			if (!seen && n < 256)
				id[n++] = ids[i];
		}
	}
	for (k = 0; k < n; k++) {
		long len = -1;

		for (f = 0; f < nf && len < 0; f++)
			len = gbdax_block(d[f], dl[f], (int)id[k], blk, (long)sizeof blk);
		size[k] = sprite ? gbda_sprite(blk, len, NULL, 0)
		                 : gbda_picture(blk, len, NULL, 0);
		if (len < 0 || size[k] < 0) {
			printf("ERR %ld %u\n", size[k], id[k]);
			return 0;
		}
	}
	if ((o = fopen(argv[1], "wb")) == NULL)
		return 2;
	total = gbda_head(id, size, n, shift, head);
	fwrite(head, 1, (size_t)total, o);
	for (k = 0; k < n; k++) {
		long len = -1, m;

		for (f = 0; f < nf && len < 0; f++)
			len = gbdax_block(d[f], dl[f], (int)id[k], blk, (long)sizeof blk);
		m = sprite ? gbda_sprite(blk, len, pic, (long)sizeof pic)
		           : gbda_picture(blk, len, pic, (long)sizeof pic);
		fwrite(pic, 1, (size_t)m, o);
		total += m;
	}
	fclose(o);
	printf("%ld\n", total);
	return 0;
}
