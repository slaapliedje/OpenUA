/* Miles AIL Global Timbre Libraries: the .AD (OPL2) and .OPL (OPL3) instrument banks of games
 * that play XMIDI through the Audio Interface Library.
 *
 * The file starts with a directory of six-byte entries, {patch, bank, offset (u32 LE)}, ended
 * by a patch and bank of FF FF. Each offset leads to a timbre: a little-endian u16 holding the
 * timbre's size in bytes (counting itself), then its data. A two-operator OPL2 timbre is 14
 * bytes:
 *
 *   0-1  size (14)          7  modulator E0h (wave select)
 *   2    transpose          8  C0h (feedback, connection)
 *   3    modulator 20h      9  carrier 20h
 *   4    modulator 40h     10  carrier 40h
 *   5    modulator 60h     11  carrier 60h
 *   6    modulator 80h     12  carrier 80h
 *                          13  carrier E0h
 *
 * Bank 127 is the drum kit: its patch numbers are the drum channel's note numbers, and a drum
 * timbre's transpose byte is the note it sounds at.
 *
 * Any other size (but 25, a four-operator OPL3 timbre) is one of Origin's time-variant timbres
 * (TVFX), which the AIL Ad Lib driver steps at 60 Hz (ailopl.h). Words are little-endian, and
 * offsets to command lists count from byte 2, after the size word:
 *
 *   0-1    size               2  transpose (or a drum's note)
 *   3      type: 1 an instrument (its pitch from the note), 2 an effect (its pitch its own)
 *   4-5    an effect's key-on time, in refreshes, less one
 *   6-53   eight parameters of six bytes: start value, key-on list, key-off list
 *          frequency (an effect's F-number << 6), modulator level and carrier level
 *          ((63 - TL) << 10), priority, feedback (<< 12, bits 1-3 of C0h), modulator and
 *          carrier MULT (<< 12), wave selects (carrier low byte, modulator high byte)
 *   54-61  when the frequency's key-on list does not start at 54: {AD, SR} words for the
 *          carrier and modulator at key-on, then again at key-off
 *   then   the lists: four-byte {command, operand} words. Command 0 jumps by the operand
 *          (from the jump), FFFF sets the value, FFFE sets register bits (the level's KSL
 *          byte, the multiplier's 20h top bits, the frequency's B0h top bits, the feedback's
 *          C0h byte), and any other command ramps: that many refreshes, adding the operand.
 */
#ifndef ADL_GTL_H
#define ADL_GTL_H

#include <stddef.h>
#include <stdint.h>

#define ADL_GTL_OPL2_SIZE 14
#define ADL_GTL_DRUM_BANK 127

struct adl_timbre {
	uint8_t bank, patch;
	uint16_t size;            /* bytes, counting the size word */
	const uint8_t *data;      /* the whole timbre, size word first */
};

struct adl_gtl {
	uint8_t *file;
	struct adl_timbre *timbres;
	size_t count;
};

/* Copies the file. Returns 1, or 0 with a message in err; free the bank either way. */
int adl_gtl_parse(const uint8_t *data, size_t size, struct adl_gtl *gtl, char *err, size_t errlen);
void adl_gtl_free(struct adl_gtl *gtl);
/* The timbre for a bank and patch, or NULL. */
const struct adl_timbre *adl_gtl_find(const struct adl_gtl *gtl, uint8_t bank, uint8_t patch);

#endif
