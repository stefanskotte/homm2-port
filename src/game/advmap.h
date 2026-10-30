/* Adventure map rules that are not one object's visit, ported from fheroes2 (GPL-2.0-or-later):
 *  - boats: Heroes::isShipMaster, ActionToBoat / ActionToCoast (heroes/heroes_action.cpp),
 *    Maps::Tile::setBoat and the boat owner colour (maps/maps_tiles.cpp), the boat of Summon Boat
 *    (spell/spell_info.cpp getSummonableBoat, getPossibleBoatPosition);
 *  - the obelisk puzzle: Puzzle::Update and its four zones (kingdom/puzzle.cpp/.h),
 *    World::CountObeliskOnMaps, Kingdom::CountVisitedObjects;
 *  - the Ultimate Artifact: World::setUltimateArtifact (world/world_loadmap.cpp),
 *    UltimateArtifact::Set (resource/artifact_ultimate.cpp), digging
 *    (Interface::AdventureMap::EventDigArtifact, World::DiggingForUltimateArtifact,
 *    MP2::getDiggingHoleSprite / isHiddenForPuzzle);
 *  - mine guardians: the captured object's troop and Maps::setMineSpellOnTile of the Haunt and
 *    Set Guardian spells, isCaptureObjectProtected;
 *  - Kingdom::IDENTIFYHERO, the Hut of the Magi's eyes (World::getAllEyeOfMagiPositions),
 *    Magellan's Maps (World::ActionForMagellanMaps).
 *
 * The state lives in tilestate.h's TileState (AdvState), set up by advmap_init at the end
 * of world_load and saved by save.c ('A').
 *
 * A hero is on a boat (fheroes2 Heroes::SHIPMASTER) exactly when it stands on water: the flag is
 * not kept, it is the hero's tile (hero_on_boat). Boats without a hero are map objects: OBJ_BOAT
 * with the boat as the tile's main part, a BOAT32 sprite (index: the direction, + 128 mirrored);
 * the map file's own boats (OBJNWAT2 23, or a boat the file has on land, which the passability
 * moves to the water next to it) become BOAT32 18 with a UID of their own in advmap_init, as
 * fheroes2 replaces them when it loads. A boat a player bought or left has its colour.
 *
 * Random numbers: the Ultimate Artifact's place, its puzzle offset and the puzzle zones' order
 * come from World.world_seed (a fixed function of it), so loading a map or a save does not draw
 * from World.seed. fheroes2 draws them with Rand::Get / Rand::Shuffle; the sets and
 * distributions are the same, the actual choices are not. Plain C99. */
#ifndef H2_ADVMAP_H
#define H2_ADVMAP_H

#include <stdint.h>

#include "action.h"
#include "ground.h"
#include "tilestate.h"

AdvState *advmap_of(const World *w);

/* World::setUltimateArtifact and UltimateArtifact::Set for a freshly loaded World (world_load
 * calls it with randobj.h's RandObjInfo): the predefined tile (-1 if none) and its radius, the
 * artifact chosen. The artifact goes on a random suitable tile in the radius, or on any suitable
 * tile at least ULTIMATE_EDGE from the edge; the puzzle offset is drawn. Clears the rest. */
void advmap_init(World *w, int tile, unsigned radius, unsigned art);

/* --- boats --- */

/* Heroes::isShipMaster */
static inline int hero_on_boat(const World *w, const Hero *h)
{
    return tile_is_water(&w->map, world_index(w, h->x, h->y));
}
/* Tile::getBoatOwnerColor: C_NONE for a neutral boat (or none). */
uint8_t advmap_boat_color(const World *w, int tile);
/* Tile::setBoat(direction, color) on a water tile: a BOAT32 part facing dir (pass.h D_*), the
 * tile's type OBJ_BOAT, passability recomputed. Appends the tile to changed. 0 if it failed. */
int advmap_put_boat(World *w, int tile, unsigned dir, uint8_t color, int32_t *changed, int *n, int max);
/* The boat leaves tile (Tile::resetMainObjectPart + resetBoatOwnerColor). Returns its direction. */
unsigned advmap_take_boat(World *w, int tile, int32_t *changed, int *n, int max);
/* ActionToBoat / ActionToCoast for hero standing next to tile (the hero's tile changes, its move
 * points are spent, its route is reset). r: the visit's result (event AE_BOARD_BOAT /
 * AE_DISEMBARK, event_arg the tile left, changed tiles). */
void advmap_board(World *w, int hero, int tile, ActionResult *r);
void advmap_disembark(World *w, int hero, int tile, ActionResult *r);
/* A hero on a boat stepping onto tile goes ashore there (isSuitableForDisembarkation). */
int advmap_can_disembark(const World *w, int hero, int tile);

/* Move hero i to tile (types, hero_at, under, x, y), as Heroes::Move2Dest does. */
void advmap_move_hero(World *w, int i, int tile);
/* World::GetTeleportEndPoints / GetWhirlpoolEndPoints: where a hero comes out of the stone liths
 * or whirlpool (type OBJ_STONE_LITHS / OBJ_WHIRLPOOL) on tile: the others of the same sprite
 * (stone liths: on land or water as this one; a whirlpool: another whirlpool object) that nobody
 * stands on. Returns how many, at most max, in map order. */
int advmap_teleport_ends(const World *w, int tile, unsigned type, int32_t *out, int max);
/* The same from a list made once (the map's stone liths and whirlpools do not change): every
 * tile with a part of either (World::_allTeleports / _allWhirlpools), at most max. */
typedef struct AdvTeleport {
    int32_t tile;
    uint16_t type; /* OBJ_STONE_LITHS or OBJ_WHIRLPOOL */
    uint8_t icn, index, water;
    uint32_t uid;
} AdvTeleport;
int advmap_teleports(const World *w, AdvTeleport *out, int max);
int advmap_teleport_ends_in(const World *w, const AdvTeleport *list, int n, int tile, int32_t *out, int max);

/* --- puzzle --- */

int advmap_puzzle_piece(const World *w, uint8_t color, int piece); /* Puzzle::test */
int advmap_puzzle_open(const World *w, uint8_t color);              /* Puzzle::count */
/* Kingdom::PuzzleMaps().Update(CountVisitedObjects(OBELISK), CountObeliskOnMaps()). Returns the
 * number of pieces opened now. */
int advmap_puzzle_update(World *w, uint8_t color);
unsigned advmap_obelisks(const World *w);        /* CountObeliskOnMaps (6 if there is none) */
unsigned advmap_obelisks_visited(const World *w, uint8_t color);

/* --- the Ultimate Artifact --- */

/* MP2::getDiggingHoleSprite for the tile's ground: ICN type and index, 0 for water. */
int advmap_hole_sprite(const World *w, int tile, unsigned *icn, unsigned *index);
/* MP2::isHiddenForPuzzle: the part is not drawn on the puzzle map. */
int advmap_hidden_for_puzzle(unsigned terrain, unsigned icn, unsigned index);
/* Tile::isSuitableForUltimateArtifact */
int advmap_tile_diggable(const World *w, int tile);

/* EventDigArtifact for hero i. Fills r with the message (title "Congratulations!" and the
 * artifact on success); on a real dig the hero's points are spent and the hole goes on the map
 * (r->changed). Returns 1 if the Ultimate Artifact was found, 0 if not, -1 if it could not dig
 * (the reason is the message). */
int advmap_dig(World *w, int hero, ActionResult *r);

/* --- mine guardians --- */

const AdvGuard *advmap_guard(const World *w, int tile); /* NULL if none */
/* Maps::setMineSpellOnTile + the captured object's troop. 0 if the table is full. */
int advmap_set_guard(World *w, int tile, unsigned spell, unsigned count);
void advmap_clear_guard(World *w, int tile);
unsigned advmap_guard_monster(unsigned spell); /* Monster(spell): GHOST, EARTH_ELEMENTAL... */

/* --- the rest --- */

/* World::getAllEyeOfMagiPositions: up to max tiles, returns how many. */
int advmap_eyes_of_magi(const World *w, int32_t *out, int max);
/* Kingdom::addMonsterUnderVisionSpell / isMonsterUnderVisionSpell for colour (ADV_VISION tiles
 * at most: further ones are not kept). advspell_new_day forgets them (Kingdom::ActionNewDay). */
void advmap_vision_add(World *w, uint8_t color, int32_t tile);
int advmap_vision_has(const World *w, uint8_t color, int32_t tile);

#endif
