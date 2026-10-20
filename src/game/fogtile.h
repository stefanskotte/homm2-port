/* Which fog image covers a fogged tile: the direction -> image selection of fheroes2's
 * drawFog (maps/maps_tiles_render.cpp, GPL-2.0-or-later).
 *
 * fheroes2 draws a tile fogged on all sides (fog direction DIRECTION_ALL) with the opaque
 * terrain-like tile TIL::CLOF32 (x + y) % 4, and any other fogged tile with one of the 34
 * ICN::CLOP32 sprites: soft cloud edges with transparent pixels and shadow (darkening)
 * pixels, optionally mirrored horizontally ("revert": drawn at x = 32 - ox - w, flipped,
 * i.e. the whole 32x32 cell mirrored). Plain C99. */
#ifndef H2_FOGTILE_H
#define H2_FOGTILE_H

#include <stdint.h>

/* Entry numbers in fog.bin (src/conv/banks.h): 0..3 CLOF32 tiles, 4..37 CLOP32 0..33. */
#define FOG_CLOF_BASE 0
#define FOG_CLOF_COUNT 4
#define FOG_CLOP_BASE 4
#define FOG_CLOP_COUNT 34
#define FOG_ENTRIES (FOG_CLOP_BASE + FOG_CLOP_COUNT)

/* fog_dir: fog_direction() of the tile at (x, y). Returns the fog.bin entry to draw over
 * the tile, with *flip = 1 when it is to be mirrored horizontally, or -1 (no fog) when the
 * tile is clear (no D_CENTER). fheroes2 alternates a few sprites by tile index % 2; map
 * widths are even, so x % 2 is used, which is the same. */
int fog_tile_for(uint16_t fog_dir, int x, int y, int *flip);

#endif
