/* The battle screen's graphics banks: names and file formats shared by the converter
 * (src/conv/battle.c, which writes them) and the engine (src/amiga/battlegfx.c, which reads
 * them). Plain C, no host or Amiga headers, so both sides compile it.
 *
 * Every static battle ICN is written as <ICN>.obj in the "H2OB" format of src/conv/banks.h
 * (24-byte records, interleaved 8-plane image, one-plane mask, one-plane shadow):
 *   CBKG*       battlefield backgrounds, one per terrain (sprite 0, 640 x 443)
 *   FRNG0001..0013  the objects along the left and right borders, one per terrain
 *   COVR0001..0024  the big central obstacles
 *   COBJ0000..0031  the cell obstacles (fheroes2 cell objects 0x80..0x9F)
 *   CMBTMISC    sprite 0: the hex grid outline
 *   TEXTBAR     status bar pieces, buttons, troop count bars
 *   CMBTHRO*, CMBTCAP*   heroes and captains, HEROFL00..06 their flags
 *   *MSL        the missiles of the shooters
 *   battle_fx_icn(0..)  the spell effects, MORALEG/B, CLOUDLUK, EXPMRL (the rainbow), LICHCLOD,
 *               the spell book (BOOK, SPELLS) and the hero / surrender dialogs (VGENBKG, VIEWGEN,
 *               SURDRBKG, SURRENDR; the hero portraits are the castle step's PORT*), the troop
 *               info window's spell icons (SPELLINL; its VIEWARMY is the hero screen's), the
 *               sieges (CASTLE*, CASTBKG*, MOATWHOL, CATAPULT, BOULDER, SMALCLOD)
 *
 * Each monster's battle sprites and animation table go to <ICN>.mon (e.g. PEASANT.mon):
 *   "H2MN", u16 version (1), u16 monster id (fheroes2 Monster::MonsterType)
 *   u32 offset of the embedded H2OB bank (from the file start)
 *   info (30 bytes, at offset 12):
 *     s16 eye x, eye y                 (fheroes2 Bin_Info eyePosition, the Blind spell)
 *     u16 move speed, shoot speed, flight speed, idle delay   (ms, after fheroes2's fixes)
 *     s16 troop count offset left, right
 *     s16 projectile offset [3] {x, y}   (TOP, FRONT, BOTTOM)
 *     u8 projectile angle count (<= 12), u8 idle animation count (<= 5)
 *   s16 projectile angles [12]         (degrees * 100, descending: 90 .. -90; offset 42)
 *   u16 idle priorities [5]            (fheroes2 idlePriority * 100: the random weights)
 *   u16 BSEQ_COUNT (offset 76), then BSEQ_COUNT x {u16 first, u16 length} into the frame list
 *   u16 n, then n x u8 sprite index (ICN image), padded to even, then n x s8 horizontal
 *     offsets (fheroes2 getCurrentFrameXOffset for the frame at the same position; 0 where
 *     there is none), padded to even
 *   the H2OB bank of the monster's ICN (all images)
 * All values big-endian. */
#ifndef H2_BATTLEDEF_H
#define H2_BATTLEDEF_H

/* Board geometry (fheroes2 Battle::Board, Battle::Cell). */
#define BATTLE_COLS 11
#define BATTLE_ROWS 9
#define BATTLE_CELLS 99 /* BATTLE_COLS * BATTLE_ROWS, spelt as in battle.h */
#define BATTLE_CELL_W 44
#define BATTLE_CELL_H 52
#define BATTLE_CELL_SIDE 32 /* height of a cell's vertical sides */
#define BATTLE_CELL_Y_OFFSET (-9) /* fheroes2 battle_interface.cpp cellYOffset */

/* The animation sequences of a monster, as fheroes2 AnimationReference builds them from the
 * BIN file (battle_animation.cpp), indexed by animation state. */
enum {
    BSEQ_STATIC,
    BSEQ_IDLE1, BSEQ_IDLE2, BSEQ_IDLE3, BSEQ_IDLE4, BSEQ_IDLE5,
    BSEQ_MOVE_START, /* first cell of a longer move:   MOVE_START + MOVE_MAIN + MOVE_TILE_END */
    BSEQ_MOVING,     /* middle cells:                  MOVE_TILE_START + MOVE_MAIN + MOVE_TILE_END */
    BSEQ_MOVE_END,   /* last cell:                     MOVE_TILE_START + MOVE_MAIN + MOVE_STOP */
    BSEQ_MOVE_QUICK, /* a move of one cell:            MOVE_ONE (or START + MAIN + STOP) */
    BSEQ_FLY_UP, BSEQ_FLY_LAND,
    BSEQ_MELEE_TOP, BSEQ_MELEE_TOP_END, BSEQ_MELEE_FRONT, BSEQ_MELEE_FRONT_END,
    BSEQ_MELEE_BOT, BSEQ_MELEE_BOT_END,
    BSEQ_RANGED_TOP, BSEQ_RANGED_TOP_END, BSEQ_RANGED_FRONT, BSEQ_RANGED_FRONT_END,
    BSEQ_RANGED_BOT, BSEQ_RANGED_BOT_END,
    BSEQ_WINCE_UP, BSEQ_WINCE_DOWN, BSEQ_WINCE, BSEQ_DEATH,
    BSEQ_COUNT
};

/* Battlefield backgrounds (fheroes2 Battle::Interface constructor: ground, trees nearby). */
enum {
    BTERRAIN_DESERT, BTERRAIN_SNOW_TREES, BTERRAIN_SNOW, BTERRAIN_SWAMP, BTERRAIN_WASTELAND,
    BTERRAIN_BEACH, BTERRAIN_LAVA, BTERRAIN_DIRT_TREES, BTERRAIN_DIRT, BTERRAIN_GRASS_TREES,
    BTERRAIN_GRASS, BTERRAIN_WATER,
    BTERRAIN_COUNT
};

#define BATTLE_MONSTERS 67 /* ids 1..66 (PEASANT .. WATER_ELEMENT) have graphics */
#define BATTLE_COVRS 24
#define BATTLE_HERO_RACES 6 /* gamedefs.h R_KNIGHT .. R_NECROMANCER */

const char *battle_monster_icn(unsigned monster);  /* NULL if none */
const char *battle_monster_bin(unsigned monster);  /* its FRM.BIN, NULL if none */
const char *battle_missile_icn(unsigned monster);  /* NULL: no missile sprite (mages: a bolt) */
const char *battle_bg_icn(unsigned terrain);       /* CBKG* */
const char *battle_frng_icn(unsigned terrain);     /* FRNG* */
/* gamedefs.h ground G_* and whether trees are near: BTERRAIN_*. */
unsigned battle_terrain_of(unsigned ground, int trees);
const char *battle_hero_icn(unsigned race, int captain);
const char *battle_flag_icn(unsigned colour); /* C_BLUE .. C_PURPLE, else the neutral flag */
/* fheroes2 cell object (0x80..0x9F): its COBJ ICN number, or -1. */
int battle_cobj_of(unsigned object);
int battle_cobj_is_ground(unsigned object); /* drawn under the units, into the background */
const char *battle_fx_icn(unsigned i); /* the effect, dialog and siege ICNs, i = 0..; NULL past the end */
const char *battle_castle_icn(unsigned race);    /* CASTLE*: walls, towers, bridge of race R_* */
const char *battle_castle_bg_icn(unsigned race); /* CASTBKG*: the castle's ground, top wall */

#endif
