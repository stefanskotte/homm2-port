/* Fog of war, ported from fheroes2 (GPL-2.0-or-later): Maps::ClearFog and
 * getSquaredScoutingRadiusLimit (maps/maps.cpp), Tile::isFog / ClearFog / getFogDirection
 * (maps/maps_tiles.h/.cpp), Maps::updateFogDirectionsInArea (maps/maps_tiles_helper.cpp),
 * Heroes::GetScoutingDistance (heroes/heroes.cpp), Castle::Scout (castle/castle.cpp),
 * CapturedObjects::ClearFog and World::ClearFog (world/world.cpp) and
 * GameStatic::getFogDiscoveryDistance (game/game_static.cpp).
 *
 * Per tile there is one fog bit per kingdom colour (bit C_* set = still fogged for that
 * colour; fheroes2 starts every tile fogged for all six colours). For drawing, a per-tile
 * fog direction cache is kept for the "view" colours (the human player; fheroes2:
 * Players::FriendColors()), updated around every clearing exactly as
 * updateFogDirectionsInArea does, so the renderer reads it for free.
 *
 * Alliances: fheroes2 clears fog for Players::GetPlayerFriends(colour), the colour and its
 * allies share their sight. fog_clear_radius and fog_clear_water clear the bits of the
 * colour's friends (Fog.friends, from World.cond by fog_set_friends / fog_game_start).
 *
 * Plain C99, no Amiga calls. */
#ifndef H2_FOG_H
#define H2_FOG_H

#include <stdint.h>

#include "herodata.h"
#include "world.h"

#define FOG_BIT(c) ((uint8_t)(1u << (c))) /* colour C_* -> fog bit */
#define FOG_MAX_W 144 /* the widest map (XL) */
#define FOG_ALL_COLOURS 0x3F              /* Color::allPlayerColors() */

/* GameStatic::getFogDiscoveryDistance */
#define FOG_DIST_CASTLE 5      /* castles and towns alike */
#define FOG_DIST_HEROES 4      /* hero base, before Scouting and the Telescope */
#define FOG_DIST_OBS_TOWER 19  /* Observation Tower */
#define FOG_DIST_MAGI_EYES 9   /* Eye of the Magi (from the Hut of the Magi) */
#define FOG_DIST_CAPTURED 3    /* owned mine, sawmill, alchemist lab, lighthouse */

typedef struct {
    int w, h;
    uint8_t *bits;  /* per tile: FOG_BIT(c) set = fogged for colour c */
    uint16_t *dir;  /* per tile: fog direction for the view colours (D_* bits of pass.h,
                     * D_CENTER = this tile is fogged; 0 = Direction::UNKNOWN = no fog) */
    uint8_t view;   /* FOG_BIT mask the dir[] cache is kept for (human + allies) */
    uint8_t friends[6]; /* per colour: the FOG_BIT mask cleared for it (itself and its allies) */
} Fog;

/* All tiles fogged for all colours, every direction DIRECTION_ALL (fheroes2's Tile
 * defaults). view: the colour whose fog is drawn (World.human). 0 on success, -1 if out of
 * memory. */
int fog_init(Fog *f, int w, int h, uint8_t view_colour);
/* Players::GetPlayerFriends for the clearings: World.cond.friends (fog_init: each colour alone). */
void fog_set_friends(Fog *f, const World *w);
void fog_free(Fog *f);

/* Tile::isFog(colour): the tile is fogged for this colour. */
static inline int fog_is(const Fog *f, int index, uint8_t colour)
{
    return (f->bits[index] & FOG_BIT(colour)) != 0;
}

/* Maps::ClearFog(tileIndex = y * w + x, scoutingDistance = radius, colour): reveals every
 * tile with dx^2 + dy^2 < limit(radius) (a rounded disc; small radii are trimmed, 7 and 8
 * use hardcoded limits, matching the original game), then, when colour is a view colour
 * and something was revealed, refreshes the fog directions one tile beyond the revealed
 * rectangle. Returns the number of tiles newly revealed for colour (fheroes2 resets the
 * pathfinder on any reveal: the caller should when this is > 0). */
int fog_clear_radius(Fog *f, int x, int y, int radius, uint8_t colour);
/* The same for a friends mask (FOG_BIT of each allied colour; see the alliance TODO). */
int fog_clear_mask(Fog *f, int x, int y, int radius, uint8_t mask);

/* World::ActionForMagellanMaps: every water tile of the map revealed for colour (Tile::ClearFog,
 * then the directions of the whole map). Returns the number of tiles revealed. */
int fog_clear_water(Fog *f, const Map *m, uint8_t colour);

/* Maps::getFogTileCountToBeRevealed: how many tiles a clearing would reveal (AI use). */
int fog_count_to_reveal(const Fog *f, int x, int y, int radius, uint8_t colour);

/* Tile::getFogDirection for the view colours (the cache); for any other colour the same
 * value is computed on the spot. D_* bits of the fogged neighbours plus D_CENTER for the
 * tile itself, off-map neighbours count as fogged; 0 = the tile is clear. */
uint16_t fog_direction(const Fog *f, int index, uint8_t colour);

/* Maps::updateFogDirectionsInArea(min, max, view) for [x0..x1] x [y0..y1] (clipped). */
void fog_update_dirs(Fog *f, int x0, int y0, int x1, int y1);
/* Interface::GameArea::updateMapFogDirections: the whole map. */
void fog_update_all_dirs(Fog *f);
/* Change the view colour (hot seat: the player whose turn it is) and rebuild dir[]. */
void fog_set_view(Fog *f, uint8_t view_colour);
/* The same for a mask of FOG_BIT colours: a tile is clear where any of them sees it (Tile::isFog
 * of a colour set; the computer players' turns in a hot seat game: all the humans). Mask 0
 * fogs every tile (updateFogDirectionsInArea for no colour: between two hot seat players). */
void fog_set_view_mask(Fog *f, uint8_t mask);

/* Heroes::GetScoutingDistance: 4 + Scouting (basic 1, advanced 2, expert 3) + 1 for a
 * Telescope (the bonus is not cumulative: several Telescopes still give 1). */
unsigned fog_hero_scout_radius(const HeroStats *s);

/* (fog_set_friends, then) World::ClearFog(colour) for every playing kingdom at the start of a new game
 * (Interface::AdventureMap::StartGame): around each castle/town of the colour (radius 5),
 * each of its heroes (scouting radius, at the hero's tile), the mines, sawmills, alchemist
 * labs and lighthouses it owns (CapturedObjects::ClearFog, radius FOG_DIST_CAPTURED; the maps
 * give none an owner, so this matters only for games set up otherwise), then
 * fog_update_all_dirs. */
void fog_game_start(Fog *f, const World *w);

/* Interface::Radar::RedrawObjects: a tile fogged for colour is not drawn on the radar; it
 * stays radar background black (COLOR_BLACK = palette index 0) - ground, heroes, castles,
 * mines, artifacts and resources alike. Nonzero = draw it black. */
static inline int fog_radar_hidden(const Fog *f, int index, uint8_t colour)
{
    return fog_is(f, index, colour);
}

#endif
