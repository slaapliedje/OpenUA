/* Host harness for platform/include/copsched.h: each input line is
 * 96 numbers (last_old[32], first_new[32], changed[32]); each output line
 * is the miss count, then "reg:wait" for the 32 writes in order. */
#include <stdio.h>
#include "copsched.h"

int main(void)
{
	short lo[CS_NREG], fn[CS_NREG];
	unsigned char ch[CS_NREG];
	cs_write out[CS_NREG];
	int i, v;

	for (;;) {
		for (i = 0; i < 3 * CS_NREG; i++) {
			if (scanf("%d", &v) != 1)
				return 0;
			if (i < CS_NREG) lo[i] = (short)v;
			else if (i < 2 * CS_NREG) fn[i - CS_NREG] = (short)v;
			else ch[i - 2 * CS_NREG] = (unsigned char)v;
		}
		printf("%d", cs_schedule(lo, fn, ch, out));
		for (i = 0; i < CS_NREG; i++)
			printf(" %d:%d", out[i].reg, out[i].wait);
		printf("\n");
	}
}
