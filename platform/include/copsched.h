/* copsched.h — when to write each colour register at a band boundary.
 *
 * The ECS backend gives every 8-row band its own 32-colour palette, and the
 * copper rewrites the registers between two bands. Those writes cannot all
 * go in the horizontal blank: a copper MOVE costs 4 colour clocks (more
 * while bitplane DMA steals its slots), 32 of them about 128 to 170, and
 * the blank between the last pixel of one line (DIWSTOP, lores pixel
 * 0x1C1) and the first of the next (DIWSTRT, 0x81) is only about 67. A
 * register written while a line is displaying changes every later pixel of
 * that line that uses it: written too early, the line above the boundary
 * shows the new colour at its right; too late, the boundary line shows the
 * old one at its left (#167, the "dashed lines at band boundaries", seen
 * on amiberry and on the MiSTer's Minimig).
 *
 * But a register is only wrong where its pixels are. Each one may be
 * written any time after its LAST use on the line above and before its
 * FIRST use on the line below, and most registers are free for far longer
 * than the blank: the scheduler orders the writes earliest deadline first,
 * holding a write back with a WAIT only when its register is still in use
 * on the line above, and packs them up against the blank. Registers whose
 * colour does not change are written last, with no waits; writing the same
 * value is harmless at any time.
 *
 * Times are in lores pixels from the start of the line above the boundary
 * (two per colour clock), the copper's WAIT granularity being 4. Pure C,
 * no Amiga headers: tests/test_copsched.py builds it on the host.
 */
#ifndef COPSCHED_H
#define COPSCHED_H

#define CS_NREG     32
#define CS_LINE     455     /* lores pixels per PAL line (227.5 CCK)      */
#define CS_X0       129     /* DIWSTRT 0x81: the first displayed pixel    */
#define CS_COST     12      /* a MOVE or a WAIT, 6 CCK (4, or more under  */
                            /* 5-plane lores bitplane DMA)                */
#define CS_MARGIN   8       /* kept clear on both sides of a use          */
/* A pixel leaves the display some time after the beam position the
 * copper compares against: a colour write at beam time t changes pixels
 * from about x = t - CS_X0 - CS_DELAY on. Measured on the MiSTer's
 * Minimig: with 0, writes timed just after a register's last use on the
 * line above still recoloured its last 6 to 20 pixels (so at least 28);
 * with 40 the title screens' boundary streaks are gone. Every boundary of
 * the test frames still schedules cleanly up to 64. */
#ifndef CS_DELAY
#define CS_DELAY    40
#endif
#define CS_NONE     (-1)

typedef struct {
	unsigned char reg;      /* colour register 0..31                      */
	short wait;             /* WAIT for this time first, or CS_NONE       */
} cs_write;

/* last_old[r]: the last x (0..w-1) using register r on the line above the
 * boundary, -1 if none; first_new[r]: the first x using it on the boundary
 * line, w if none; changed[r]: nonzero when the two bands' colours for r
 * differ. Fills out[0..31] in the order to write them; returns how many
 * changed registers miss their deadline (0 when the schedule is clean). */
static int cs_schedule(const short last_old[CS_NREG],
                       const short first_new[CS_NREG],
                       const unsigned char changed[CS_NREG],
                       cs_write out[CS_NREG])
{
	long rel[CS_NREG], dl[CS_NREG];
	unsigned char done[CS_NREG];
	int r, n = 0, k = 0, miss = 0, left;
	long t, t0;

	for (r = 0; r < CS_NREG; r++) {
		done[r] = 0;
		if (!changed[r])
			continue;
		n++;
		rel[r] = last_old[r] >= 0
		       ? CS_X0 + CS_DELAY + last_old[r] + 1 + CS_MARGIN : 0;
		dl[r] = CS_LINE + CS_X0 + CS_DELAY + first_new[r] - CS_MARGIN;
	}
	/* pack against the blank: nothing earlier than the n writes need */
	t0 = CS_LINE + CS_X0 + CS_DELAY - CS_MARGIN - (long)n * CS_COST;
	if (t0 < 0)
		t0 = 0;
	for (r = 0; r < CS_NREG; r++)
		if (changed[r] && rel[r] < t0)
			rel[r] = t0;

	t = -1;
	left = n;
	while (left > 0) {
		int best = -1;
		long next = -1;

		for (r = 0; r < CS_NREG; r++) {
			if (!changed[r] || done[r])
				continue;
			if (rel[r] <= t) {
				if (best < 0 || dl[r] < dl[best])
					best = r;
			} else if (next < 0 || rel[r] < next)
				next = rel[r];
		}
		if (best < 0) {
			/* nothing free yet: wait for the next release */
			t = next;
			for (r = 0; r < CS_NREG; r++)
				if (changed[r] && !done[r] && rel[r] <= t
				 && (best < 0 || dl[r] < dl[best]))
					best = r;
			out[k].reg = (unsigned char)best;
			out[k].wait = (short)t;
			t += CS_COST;           /* the WAIT itself */
		} else {
			out[k].reg = (unsigned char)best;
			out[k].wait = CS_NONE;
		}
		t += CS_COST;
		if (t > dl[best])
			miss++;
		done[best] = 1;
		k++;
		left--;
	}
	for (r = 0; r < CS_NREG; r++)
		if (!changed[r]) {
			out[k].reg = (unsigned char)r;
			out[k].wait = k == 0 ? (short)t0 : CS_NONE;
			k++;
		}
	return miss;
}

#endif /* COPSCHED_H */
