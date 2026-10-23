/* Terrain types and movement costs, ported from fheroes2 (GPL-2.0-or-later) maps/ground.cpp
 * (Maps::Ground::getGroundByImageIndex, GetPenalty) and WorldPathfinder::getMovementPenalty
 * (world/world_pathfinding.cpp).
 *
 * Ground values are fheroes2's Maps::Ground bit values, so they can be OR-ed into sets. Costs are
 * in fheroes2 movement points: 100 = one straight step on normal ground. */
#ifndef H2_GROUND_H
#define H2_GROUND_H

#include <stdint.h>

#include "../conv/mp2.h"

enum {
    G_UNKNOWN = 0x000, G_DESERT = 0x001, G_SNOW = 0x002, G_SWAMP = 0x004, G_WASTELAND = 0x008,
    G_BEACH = 0x010, G_LAVA = 0x020, G_DIRT = 0x040, G_GRASS = 0x080, G_WATER = 0x100
};

/* Pathfinding secondary skill level (fheroes2 Skill::Level). */
enum { SKILL_NONE = 0, SKILL_BASIC = 1, SKILL_ADVANCED = 2, SKILL_EXPERT = 3 };

#define GROUND_ROAD_PENALTY 75     /* Maps::Ground::roadPenalty */
#define GROUND_DEFAULT_PENALTY 100 /* Maps::Ground::defaultGroundPenalty */

/* Maps::Ground::getGroundByImageIndex: the ground of a GROUND32.TIL image index. */
unsigned ground_of_terrain(unsigned terrain_image_index);

/* Maps::Ground::GetPenalty for a ground type: the cost of leaving a tile of that ground in a
 * straight line, without the road rule. Desert 200/175/150/100 (none/basic/advanced/expert),
 * swamp 175/150/125/100, snow 150/125/100/100, wasteland and beach 125/100/100/100, rest 100. */
unsigned ground_penalty(unsigned ground, unsigned pathfinding_level);

/* GetPenalty(tile, level) for map tile `index` (again without the road rule). */
unsigned ground_tile_penalty(const Map *m, int index, unsigned pathfinding_level);

/* Maps::Tile::isWater: terrain image < 30. */
static inline int tile_is_water(const Map *m, int index) { return m->tiles[index].terrain < 30; }

/* Maps::Tile::isRoad: a ground-layer part of the tile (as loaded) is a road sprite. Top-layer parts
 * do not count; the castle entrance sprites (OBJNTOWN/OBJNTWRD) do. */
int tile_has_road(const Map *m, int index);

/* WorldPathfinder::getMovementPenalty without the "last move" rule (which depends on the hero's
 * remaining points): 75 if both tiles are roads, else ground_tile_penalty(from); then times 3/2
 * (integer) when dir is diagonal. dir is a pass.h D_* bit. */
unsigned ground_move_cost(const Map *m, int from, int to, unsigned dir, unsigned pathfinding_level);

#endif
