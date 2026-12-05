/*
 * gbsave.h — a Dark Queen of Krynn saved game (SAVGAMx.QSV) read as the game
 * writes it (ADR-0026 step (f)). Plain C99 with no engine, shim or platform
 * headers, so it builds on the host for tests/test_gbsave.py; the caller
 * reads the file.
 *
 * tools/gbsave.py is the reference and its docstring has the layout: script
 * memory one byte a cell, the party's square and facing, then the party as
 * .QCH records back to back (src/engine/qch.c reads each).
 */
#ifndef ENGINE_GBSAVE_H
#define ENGINE_GBSAVE_H

#define GBV_SIZE      7965      /* every save the game writes              */
#define GBV_CELLS     1024      /* script cells 0x001..0x400               */
#define GBV_MEMBERS   8

#define GBV_CELL_FACING 0x11    /* 0=N 1=E 2=S 3=W                         */
#define GBV_CELL_MAP    0x13    /* the map loaded                          */
#define GBV_CELL_SCRIPT 0x16    /* the script running                      */
#define GBV_CELL_PLACE  0x0d    /* the selected member's place, from 0     */
#define GBV_CELL_SEARCH 0x19    /* 1 while searching (Search on, or Look)  */
#define GBV_CELL_PARTY  0x20    /* members in the party, companions too    */
#define GBV_CELL_FALLEN 0x15    /* monsters fallen in the last fight       */
#define GBV_CELL_EDGE   0x21    /* the last step stopped at the map's edge */
/* The clock is script memory: cells 5..11 are rounds, minutes, tens of
 * minutes, hours, days, months and years (FRUA's game record h[5..11],
 * the same seven fields and radices 10/10/6/24/30/12/100). */
#define GBV_CELL_CLOCK  0x05
#define GBV_CLOCK_N     7

/* VAULT<c>.DAT: FRUA's vault file (12 bytes of money, 0xffff and a count,
 * the items) with 17-byte item records, always 50 of them. */
#define GBV_VAULT_SIZE  866

#define GBV_ESHORT   -1         /* shorter than the header                 */
#define GBV_ECOUNT   -2         /* more party records than a party holds   */
#define GBV_ERECORD  -3         /* a record runs past the end              */

typedef struct gbv_save {
	const unsigned char *cells;             /* cell n is cells[n - 1]       */
	unsigned char x, y;                     /* x east, y south              */
	unsigned char facing;                   /* 0=N 1=E 2=S 3=W              */
	unsigned char desc;                     /* the square's descriptor      */
	unsigned short backdrop;                /* 1033: LOAD_FILES' art set    */
	unsigned char map, script;
	unsigned      members;
	long          at[GBV_MEMBERS];          /* each record, a .QCH          */
	long          len[GBV_MEMBERS];
} gbv_save;

/* Read the save `q` (`len` bytes; it must stay in memory while `s` is used).
 * 0, or a GBV_E code. */
int gbv_read(const unsigned char *q, long len, gbv_save *s);

/* The length of the record at `at`, walked as the game links it, or a GBV_E
 * code. */
long gbv_record_length(const unsigned char *q, long len, long at);

/* Write a save the game loads (ADR-0026 decision 4; tools/gbsave.py
 * write_qsv): `cells` the 1024 script cells (cell n at n-1), the square,
 * facing 0..3, the square's descriptor, the area's art set (LOAD_FILES'
 * second operand, offset 1033; 0 keeps the base's: a save holding 0 there
 * does not load), and `n` party records as .QCH
 * bytes. What is not identified comes from `base` (`blen` bytes), a save
 * the game wrote: bytes 1027 and 1029..1036 and the block after its
 * records, cut off at GBV_SIZE; NULL gives zeros and 17 bytes of 0xff.
 * Writes GBV_SIZE bytes into `out` (room for `max`) and returns GBV_SIZE,
 * or a GBV_E code (GBV_ESHORT: no room, or the base is not a save;
 * GBV_ECOUNT: too many records, or they do not fit). */
long gbv_write(const unsigned char *cells, unsigned char x, unsigned char y,
               unsigned char facing, unsigned char desc, unsigned short backdrop,
               const unsigned char *const *rec, const long *rlen, unsigned n,
               const unsigned char *base, long blen,
               unsigned char *out, long max);

/* CHAMPIONS' AND DEATH KNIGHTS' saves (tools/gbsave.py Gen1Save has the
 * layout): SAVGAMx.DAT (Champions, script cells a 16-bit word each) or
 * SAVGAMx.PTY (Death Knights, a byte each) in SAVE, the members in
 * CHRDAT<slot><place> files beside it. Three blocks of script cells
 * (0x4b00.., 0x7c00.., 0x7a00..), the square, the states, the wall sets
 * and the members' file names. */
#define GBS1_COK_SIZE   5469
#define GBS1_DKK_SIZE   2913
#define GBS1_MEMBERS    8
#define GBS1_NAME       41      /* string[40]                              */
#define GBS1_CELL_MAP     0x4bc5  /* the 3D map loaded, a GEO block id     */
#define GBS1_CELL_SCRIPT  0x4bf2  /* the script running                    */
#define GBS1_CELL_DUNGEON 0x4be6  /* 1 in a dungeon                        */
#define GBS1_CELL_CLOCK   0x4bc7  /* minutes, tens of minutes, hours       */
/* 0x4bf0 east-west, 0x4bf1 north-south: the square the party stood on
 * before its last step (COAB area1 lastXPos/lastYPos, set every pass of
 * the 3D loop just before the step; script 32 puts the party back there) */
#define GBS1_CELL_LAST    0x4bf0
#define GBS1_CELL_TRAIN   0x7ea8  /* classes the training hall trains     */
/* COMBAT with no monsters (COAB ovr003 CMD_Combat, area2 EnterShop 0x6d8,
 * field_6DA, EnterTemple 0x5c4 in word cells) */
#define GBS1_CELL_SHOP    0x7f6c  /* 1: the next COMBAT is a shop          */
#define GBS1_CELL_PRICE   0x7f6d  /* its prices, sixteenths of list price  */
#define GBS1_CELL_TEMPLE  0x7ee2  /* 1: the next COMBAT is a temple        */
/* camping (COAB area2 rest_incounter_period 0x5a4 / _percentage 0x5a6;
 * Death Knights' GAME.OVR 0x284f5): an encounter roll every so many
 * five-minute rest ticks, and its chance in 100; preCampCheck sets them */
#define GBS1_CELL_REST_PERIOD 0x7ed2
#define GBS1_CELL_REST_CHANCE 0x7ed3
/* Death Knights counts the party's saves here, 0..9 (GAME.OVR 0x117a5,
 * the camp menu's Save): the tenth asks the manual's word (0xe8cf, "what
 * is word #"), which the port never does, and starts the count again */
#define GBS1_CELL_SAVES 0x4cf6
/* The overland (Champions GAME.OVR 0x19b9a..0x1a46b): the party's square
 * on the 38 x 15 map (area1 0x186/0x188), set while 0x4be6 is 0; the menu
 * there runs while 0x4cf7 (area1 0x3ee) is set; 0x4bea reads the
 * direction just picked, 0..7 from north clockwise (GAME.OVR 0x9a26: the
 * engine's own byte, not the cell); a script that sets 0x7ec9 (area2
 * 0x592) to 255 in vmRun1 cancels the step. */
#define GBS1_CELL_OVX     0x4bc3
#define GBS1_CELL_OVY     0x4bc4
#define GBS1_CELL_OVMENU  0x4cf7
#define GBS1_CELL_DIR     0x4bea
#define GBS1_CELL_NOSTEP  0x7ec9
#define GBS1_OV_W         38
#define GBS1_OV_H         15

typedef struct gbs1_save {
	const unsigned char *data;
	int           dkk;                      /* Death Knights' layout        */
	int           width;                    /* bytes a cell: 2 or 1         */
	long          block[3];                 /* where each cell block starts */
	unsigned char game_area;
	unsigned char x, y;                     /* x east, y south              */
	unsigned char facing;                   /* 0=N 1=E 2=S 3=W              */
	unsigned char wall, backdrop;
	unsigned char last_state, state;
	int           nsets;                    /* 3 Champions, 4 Death Knights */
	short         sets[4][2];               /* (block id, set id); -1 none  */
	unsigned      members;
	char          names[GBS1_MEMBERS][GBS1_NAME];   /* C strings          */
} gbs1_save;

/* Read `q` (`len` bytes, kept in memory while `s` is used); which game's
 * save it is goes by the size. 0, or GBV_ESHORT (neither size) or
 * GBV_ECOUNT (more members than a party holds). */
int gbs1_read(const unsigned char *q, long len, gbs1_save *s);

/* Script cell `addr` as saved; 0 for a cell the save does not hold. */
unsigned gbs1_cell(const gbs1_save *s, unsigned addr);

/* The script cells a save holds, the three blocks in order. */
#define GBS1_CELLS      (0x400 + 0x400 + 0x200)
#define GBS1_DUNGEON_MAP  4     /* COAB GameState DungeonMap               */
#define GBS1_CAMPING      2     /* ... Camping                             */

/* The index into a GBS1_CELLS array of cell `addr`, or -1. */
int gbs1_cell_index(unsigned addr);

/* Write a save the game loads (tools/gbsave.py write_gen1): the game's own
 * save `base` (`blen` bytes; which game, the game area, and what is not
 * given) with `cells` (GBS1_CELLS values in block order, NULL keeps the
 * base's), the square, facing 0..3, the wall slot ahead, the square's
 * backdrop byte, the two game states (-1 keeps the base's), the wall sets
 * (`sets` of `nsets` pairs, NULL keeps the base's; pairs past nsets are
 * -1) and `n` members' file names (C strings, CHRDAT<slot><place>). Writes
 * blen bytes into `out` (room for `max`) and returns blen, or a GBV_E
 * code. */
long gbs1_write(const unsigned char *base, long blen,
                const unsigned short *cells,
                unsigned char x, unsigned char y, unsigned char facing,
                unsigned char wall, unsigned char backdrop,
                int last_state, int state,
                const short (*sets)[2], int nsets,
                const char *const *names, unsigned n,
                unsigned char *out, long max);

#endif
