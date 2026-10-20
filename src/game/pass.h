/* Adventure map passability, ported from fheroes2 (GPL-2.0-or-later): Maps::Tile::
 * setInitialPassability / updatePassability / isPassableFrom (maps/maps_tiles.cpp) and
 * isMovementAllowedForColor (world/world_pathfinding.cpp).
 *
 * pass_compute() reproduces the tile state fheroes2 has when World::PostLoad computes passability
 * for an original .MP2/.MX2 map: before passability it performs the load-time changes of
 * World::LoadMapMP2 / ProcessNewMP2Map that matter for it (Thatched Hut remap, the OBJNCRCK 226
 * part, random castle sprites and types, fixMP2MapTileObjectType, hero sprite removal, events,
 * boats, mines, monsters, the hacked boat on land, the predefined Ultimate Artifact,
 * updateObjectType of empty tiles). It works on a private copy; the Map is not modified, and must
 * be passed as loaded (heroes still on their OBJ_HERO tiles: they are stripped internally, as
 * fheroes2 removes the MINIHERO sprite and keeps the object below the hero).
 *
 * Each pass[] entry: bits 0-8 are the directions from which the tile can be entered / to which it
 * can be left (the same set, as in fheroes2), the D_* bits below; bits 9-15 are PF_* flags with
 * the static facts pass_can_move needs. Use PASS_DIRS(p) == 0 to test "impassable". */
#ifndef H2_PASS_H
#define H2_PASS_H

#include <stdint.h>

#include "../conv/mp2.h"

/* fheroes2 Direction bits. */
enum {
    D_TOP_LEFT = 0x01, D_TOP = 0x02, D_TOP_RIGHT = 0x04, D_RIGHT = 0x08, D_BOTTOM_RIGHT = 0x10,
    D_BOTTOM = 0x20, D_BOTTOM_LEFT = 0x40, D_LEFT = 0x80, D_CENTER = 0x100
};
#define DIRECTION_TOP_ROW (D_TOP_LEFT | D_TOP | D_TOP_RIGHT)
#define DIRECTION_BOTTOM_ROW (D_BOTTOM_LEFT | D_BOTTOM | D_BOTTOM_RIGHT)
#define DIRECTION_CENTER_ROW (D_LEFT | D_CENTER | D_RIGHT)
#define DIRECTION_ALL (DIRECTION_TOP_ROW | DIRECTION_BOTTOM_ROW | DIRECTION_CENTER_ROW)
#define DIRECTION_ALL_CORNERS (D_TOP_LEFT | D_TOP_RIGHT | D_BOTTOM_LEFT | D_BOTTOM_RIGHT)

#define PASS_DIRS(p) ((p) & DIRECTION_ALL)

/* PF_* flags in bits 9-15 of a pass[] entry. "Static" = the map as loaded, heroes stripped. */
enum {
    PF_WATER = 0x0200,        /* Tile::isWater */
    PF_ROAD = 0x0400,         /* Tile::isRoad */
    PF_PARTS_CLEAR = 0x0800,  /* main and ground parts are road/stream/flag/shadow/terrain only
                               * (the object-part half of isSuitableForDisembarkation) */
    PF_SUMMON_PARTS = 0x1000, /* the object-part half of isSuitableForSummoningBoat */
    PF_DISEMBARK = 0x2000,    /* isSuitableForDisembarkation with the static object type */
    PF_BOAT = 0x4000,         /* static object type is OBJ_BOAT */
    PF_SHIPWRECK = 0x8000     /* static object type is OBJ_SHIPWRECK */
};

/* Directions in the order fheroes2 uses (Direction::allNeighboringDirections). */
extern const uint16_t pass_dirs[8];

/* Direction::Reflect. */
unsigned dir_reflect(unsigned dir);
/* Maps::isValidDirection / GetDirectionIndex (index of the neighbour, -1 if off the map). */
int dir_neighbour(const Map *m, int index, unsigned dir);

/* Passability of every tile (out[w*h]), as fheroes2 World::updatePassabilities computes it. */
void pass_compute(const Map *m, uint16_t *out);

/* The same, plus types[w*h] (may be NULL): each tile's main object type after loading
 * (fheroes2 Tile::getMainObjectType(false)); hero tiles hold the type of the object under the
 * hero. The game keeps types[] up to date (OBJ_HERO where a hero stands, boats...). */
void pass_compute_ex(const Map *m, uint16_t *pass, uint16_t *types);

/* isMovementAllowedForColor(from, dir, color, ignoreFog = false, summonBoat = false): may a hero on
 * tile `from` (on a boat iff that tile is water) step in direction dir? Includes the rule that a
 * boat cannot cut a land corner diagonally, the from tile's exit directions and the target's
 * Tile::isPassableFrom(reflect(dir), fromWater).
 * types: live main object types (NULL = the static ones encoded in the PF_* flags). color is
 * unused for now. TODO hooks: fog (isFog(color)), allied heroes and allied castle entrances are
 * inaccessible - these need the game's kingdom data; the Summon Boat case is not handled.
 * Walking *through* an action tile and monster zones of control are the pathfinder's business
 * (isTileAvailableForWalkThrough, getMonstersProtectingTile). */
int pass_can_move_ex(const Map *m, const uint16_t *pass, const uint16_t *types, int from, unsigned dir, uint8_t color);
int pass_can_move(const Map *m, const uint16_t *pass, int from, unsigned dir);

/* Tile::isSuitableForDisembarkation for a live object type. */
int pass_can_disembark(const uint16_t *pass, const uint16_t *types, int index);

#endif
