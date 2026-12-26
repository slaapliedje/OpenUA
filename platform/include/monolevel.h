/*
 * monolevel.h — a palette entry's grey level for a 1-bit display that
 * dithers the colour game (ST High, a black-and-white Mac).
 *
 * The real Mac's B&W mode draws its own 1-bit chrome: solid black text
 * panels, solid white text, a light stone frame with black cracks, the
 * pictures dithered (data/mac-mono-ref/). The colour game's palette has
 * that chrome at fixed places: entries 0..15 are FRUA's text colours (0
 * black, 8 the dark grey of a disabled button) and 16..31 the stone frame's
 * palette, 23 its flat panel fill and 31 its dark cracks; black (0) on
 * those screens is engraved, disabled text and the panels' outlines, which
 * go to a grey stipple, as the Mac's disabled text is. While 16..31 hold
 * the frame's colours (a full-screen picture may load its own there) those
 * 32 entries take the Mac's look; every other entry, and all of them on a
 * screen without the frame, is its brightness lifted toward its brightest
 * channel (so saturated colours stand off grey), contrast 1.5.
 *
 * Levels are 0 (black) .. 16 (white), for a 4x4 ordered dither.
 * Plain C, no platform headers: platform/display_sthigh.c and
 * platform/mac/display_mac.c both include it.
 */
#ifndef MONOLEVEL_H
#define MONOLEVEL_H

#define MONO_LEVELS 16

/* The stone frame's palette, entries 16..31, as FRUA's FRAME art installs it. */
static const unsigned char mono_frame_rgb[16][3] = {
	{ 167, 167, 167 }, { 159, 155, 155 }, { 147, 147, 147 }, { 135, 135, 135 },
	{ 131, 131, 131 }, { 119, 123, 119 }, { 111, 107, 107 }, {  91,  83,  79 },
	{ 111, 107,  99 }, {  99,  95,  91 }, {  99,  83,  83 }, {  83,  79,  67 },
	{  75,  67,  59 }, {  71,  63,  59 }, {  63,  51,  51 }, {  27,  27,  39 },
};

#define MONO_PANEL 23           /* the frame's flat panel fill */

static inline int mono_near(int a, int b)
{
	int d = a - b;
	return d >= -8 && d <= 8;
}

/* 1 when rgb[16..31] (rgb is 256 x 3 bytes) is the stone frame's palette. */
static inline int mono_frame_up(const unsigned char (*rgb)[3])
{
	int i, c;

	for (i = 0; i < 16; i++)
		for (c = 0; c < 3; c++)
			if (!mono_near(rgb[16 + i][c], mono_frame_rgb[i][c]))
				return 0;
	return 1;
}

/* The photographic level: brightness averaged with the brightest channel
 * (saturated colours stand off grey), contrast 1.5 about mid-grey, 0..16.
 * Chosen by rendering the VM's frames side by side: 1.8 crushes the fight
 * floor (51,51,59) to black, none (or a lift of the darks) leaves the
 * figures washed into it; 1.5 keeps a dark stipple floor under clear
 * figures and the 3D view's stars. */
static inline int mono_photo_level(int r, int g, int b)
{
	int lum = (2 * r + 5 * g + b) >> 3;
	int mx = r > g ? r : g;
	int l;

	if (b > mx) mx = b;
	l = ((lum + mx) / 2 - 128) * 3 / 2 + 128;
	if (l < 0) l = 0;
	if (l > 255) l = 255;
	return (l * MONO_LEVELS + 127) / 255;
}

/* Entry idx's level; frame_up from mono_frame_up(). */
static inline int mono_level(int idx, const unsigned char (*rgb)[3], int frame_up)
{
	int r = rgb[idx][0], g = rgb[idx][1], b = rgb[idx][2];

	if (frame_up && idx < 32) {
		int lum = (2 * r + 5 * g + b) >> 3;

		if (idx == MONO_PANEL)
			return 0;                       /* solid black panels */
		if (idx == 0)
			return MONO_LEVELS / 2;         /* black: engraved (disabled)
			                                 * text and the panels' outlines,
			                                 * grey on the Mac's black */
		if (idx < 16) {                         /* text colours */
			if (lum < 48)
				return 0;
			if (r == g && g == b && lum < 128)
				return MONO_LEVELS / 2;     /* disabled grey: stipple */
			return MONO_LEVELS;                 /* solid white text */
		}
		if (lum < 48)
			return 0;                       /* the stone's cracks */
		return 11 + (lum - 48) * 5 / 120 > MONO_LEVELS
		    ? MONO_LEVELS : 11 + (lum - 48) * 5 / 120;  /* light stone */
	}
	return mono_photo_level(r, g, b);
}

#endif /* MONOLEVEL_H */
