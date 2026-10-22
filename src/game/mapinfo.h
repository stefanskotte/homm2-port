/* What the scenario list and the game setup show of a map: its header (the first 428 bytes of
 * an .MP2 / .MX2 file), read as fheroes2's Maps::FileInfo::readMP2Map does
 * (maps/maps_fileinfo.cpp, GPL-2.0-or-later). Plain C, no Amiga calls.
 *
 * Header layout (little-endian): u32 magic 0x0000005C, u16 difficulty (0..3), u8 width,
 * u8 height, 6 x u8 kingdoms present, 6 x u8 humans allowed, 6 x u8 computers allowed (in
 * colour order blue, green, red, yellow, orange, purple), at 29 u8 victory condition, at 34
 * u8 loss condition, at 38 6 x u8 races (0..5, 6 multiple, 7 random), at 58 the name (16
 * bytes), at 118 the description (200 bytes). */
#ifndef H2_MAPINFO_H
#define H2_MAPINFO_H

#include <stddef.h>
#include <stdint.h>

#define MAPINFO_HEADER 428

enum { MAP_RACE_MULTI = 6, MAP_RACE_RANDOM = 7 }; /* race values in the file */
#define RACE_MULTI 7 /* a player race shown as "Multi" (R_RANDOM, 6, is "Random") */

/* fheroes2 Maps::FileInfo victory / loss condition types (the icons REQUESTS 30+v, 36+l). */
enum { VIC_DEFEAT_EVERYONE, VIC_CAPTURE_TOWN, VIC_KILL_HERO, VIC_OBTAIN_ARTIFACT, VIC_DEFEAT_OTHER_SIDE, VIC_COLLECT_GOLD };
enum { LOSS_EVERYTHING, LOSS_TOWN, LOSS_HERO, LOSS_OUT_OF_TIME };

typedef struct {
    char name[17];
    char desc[201];
    uint8_t difficulty;              /* the map's own: DIFF_EASY..DIFF_EXPERT */
    uint8_t w, h;
    uint8_t kingdoms, humans, computers; /* colour masks: bit C_* */
    uint8_t race[6];                 /* as in the file: 0..5, MAP_RACE_MULTI, MAP_RACE_RANDOM */
    uint8_t victory, loss;
    uint8_t expansion;               /* a Price of Loyalty map (.MX2), set by the caller */
} MapInfo;

/* A map of the scenario list: its file name (in the maps drawer) and header. */
typedef struct {
    char file[32];
    MapInfo mi;
} MapListEntry;

/* Read the header; 0 if it is a map a human can play (fheroes2 rejects the others). */
int mapinfo_read(const uint8_t *hdr, size_t len, MapInfo *mi);
/* The colours in mask. */
int mapinfo_count(uint8_t mask);
/* Map size class for the icons and the size filter: 0 small (36), 1 medium (72), 2 large
 * (108), 3 extra large (144), -1 other. */
int mapinfo_size_class(const MapInfo *mi);
/* fheroes2 Difficulty::String. */
const char *difficulty_name(unsigned d);
/* Colour c's race as the setup shows it: R_KNIGHT..R_NECROMANCER, R_RANDOM or RACE_MULTI. */
unsigned mapinfo_race(const MapInfo *mi, unsigned c);
/* The player may choose the race (fheroes2 FileInfo::AllowChangeRace: random races only). */
int mapinfo_race_choosable(const MapInfo *mi, unsigned c);
/* fheroes2 Race::String: R_*, R_RANDOM "Random", RACE_MULTI "Multi". */
const char *race_name(unsigned r);
/* Hot seat (fheroes2 getValidMaps for humanPlayerCount n >= 2): the map can be played by n
 * human players - no more human-only colours than n, and at least n colours humans may play. */
int mapinfo_hot_seat_ok(const MapInfo *mi, int n);
/* The human colours a hot seat game of n players starts with (fheroes2 Players::Init with
 * updatePlayers): the human-only colours, then the colours a human or the computer may play,
 * in colour order, up to n. Bit per C_*. */
uint8_t mapinfo_hot_seat_humans(const MapInfo *mi, int n);
/* The colours a human or the computer may play (FileInfo::AllowCompHumanColors): the setup
 * screen swaps human and computer players among these. */
static inline uint8_t mapinfo_comp_human(const MapInfo *mi) { return (uint8_t)(mi->humans & mi->computers & mi->kingdoms); }

/* Case-insensitive order by map name, then file name (the scenario list's sort). */
int mapinfo_compare(const MapListEntry *a, const MapListEntry *b);

#endif
