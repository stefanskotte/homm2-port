/* Changes to the adventure map's object parts during the game, ported from fheroes2
 * (GPL-2.0-or-later): Maps::removeObjectFromMapByUID / Tile::removeObjectPartsByUID /
 * Tile::sortObjectParts / Tile::updateObjectType (maps/maps_tiles_helper.cpp, maps/maps_tiles.cpp)
 * and Tile::setOwnershipFlag / Tile::updateFlag (the FLAG32 parts of captured objects).
 *
 * The Map stays the source of truth for the parts: World.pass and World.types are recomputed
 * from it for the tiles around a change by running pass_compute_ex() on a small window of the
 * map (pass.c has no single-tile entry point; its results only depend on a few tiles around
 * each tile, so a window with a 4-tile margin gives the same values as the whole map).
 * MapTile.object_type is rewritten with fheroes2's updated main object type (Tile::
 * updateObjectType) so that the recomputation sees the new type.
 *
 * Adding a part (flags) moves the tile's parts to the end of Map.parts (realloc): pointers into
 * Map.parts held across these calls become invalid; indices (MapTile.first_part) stay valid. */
#ifndef H2_MAPEDIT_H
#define H2_MAPEDIT_H

#include <stdint.h>

#include "../conv/mp2.h"
#include "world.h"

/* Remove every part with this uid from around_tile and, flooding over neighbours that held
 * parts of the object, from the rest of the map (removeObjectFromMapByUID), and give each
 * changed tile its updated object type in MapTile.object_type. The changed tiles are stored in
 * changed[0..max) (more are not reported but still changed); returns their number. */
int map_remove_object(Map *m, uint32_t uid, int around_tile, int32_t *changed, int max);

/* Tile::updateObjectType on the Map tile (object_type). */
void map_update_object_type(Map *m, int tile);

/* Insert a part into a tile: ground parts go after the other ground parts of a layer not below
 * theirs (stable order by layer, as mp2.c sorts them), top parts (layer L_TOP) last. 0 if out of
 * memory. */
int map_add_part(Map *m, int tile, const MapPart *p);

/* The tile's part with this ICN and uid (ground or top), NULL if none. */
MapPart *map_find_part(Map *m, int tile, unsigned icn, uint32_t uid);

/* Tile::updateFlag: color C_NONE removes the FLAG32 parts with this uid from the tile, else the
 * existing one gets sprite `index` or a new one is added (top layer if top, else ground). Returns
 * 1 if the tile changed. */
int map_update_flag(Map *m, int tile, uint8_t color, unsigned index, uint32_t uid, int top);

/* Tile::setOwnershipFlag for the object of `type` whose action tile is `tile` (mine, lighthouse,
 * alchemist lab, sawmill, castle; other types have no flag). color: C_* or C_NONE (a neutral
 * castle keeps grey flags). Changed tiles are appended to changed[*n..max). */
void map_set_ownership_flag(Map *m, int tile, unsigned type, uint8_t color, int32_t *changed, int *n, int max);

/* Recompute w->pass and w->types for the given tiles and their 8 neighbours from the Map
 * (Tile::setInitialPassability / updatePassability of removeObjectPartsByUID). A hero standing on
 * a recomputed tile keeps OBJ_HERO in w->types and gets the new type as Hero.under. */
void map_refresh_tiles(World *w, const int32_t *tiles, int n);

#endif
