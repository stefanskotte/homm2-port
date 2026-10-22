/* Static map tiles composed by the CPU in fast RAM.
 *
 * A composite is one 32x32 map tile with everything that does not move drawn into it in the
 * game's layer order: terrain, roads and background, shadows, objects, tops, including the
 * parts of the tile above that reach down into it (object parts never reach sideways).
 * Layout: 8 planes x 32 rows, one longword per plane row. Strips scrolled into view are then
 * plain copies of composites into the ring, the cheapest possible write to chip RAM.
 *
 * Animated parts are drawn with their frame for the current animation tick; composites of
 * tiles with animation in them are composed again when the tick has moved on. */
#ifndef H2_MAPCOMP_H
#define H2_MAPCOMP_H

#include <exec/types.h>

#include "ring.h"

BOOL comp_init(void); /* after load_assets() */
void comp_free(void);
/* The composite of map tile (tx, ty), composed on first use; a blank one outside the map. */
const ULONG *comp_get(LONG tx, LONG ty);
ULONG comp_composed(void); /* how many have been composed so far */
void comp_set_tick(ULONG tick);
BOOL comp_animated(LONG tx, LONG ty); /* does the tile change with the tick? */

/* Objects that move (heroes, later boats) are drawn into the composites too, piece by piece
 * per tile in the game's layer order (fheroes2 GameArea::Redraw's "tile-unfit" objects), so
 * that castles, trees and tops hide them correctly. Positions are relative to the top left
 * of the tile the object stands on. */
#define MV_NONE 0xFFFF
enum { MK_HERO, MK_STATIC }; /* walking hero (or boat); monster standing on its tile */
typedef struct {
    UBYTE kind;            /* MK_*: they are sorted into the passes differently */
    WORD tx, ty;           /* the tile it stands on */
    WORD nx, ny;           /* the tile it is stepping to, = (tx, ty) when standing */
    UWORD body, flag, shadow; /* sprite ids, MV_NONE if none */
    WORD bx, by, fx, fy, sx, sy; /* their top left corners */
    BOOL flip;             /* body and flag mirrored (facing left) */
    /* For MK_STATIC "flag" is the animation frame drawn over the body; body and frame carry
     * their own shadows, which go into the shadow pass. */
    BOOL in_castle;        /* stands in a castle entrance: the horse goes over the road */
} Mover;

BOOL comp_set_movers(const Mover *m, UWORD n); /* FALSE: out of memory */
/* Mover i now stands on another tile (it was on (otx, oty)). */
void comp_mover_moved(UWORD i, LONG otx, LONG oty);
/* Tiles touched by a mover, inclusive. */
void comp_mover_tiles(const Mover *m, LONG *tx0, LONG *ty0, LONG *tx1, LONG *ty1);
/* The selected hero's route: per map tile the sprite id + 1 of its mark, 0 for none. The
 * marks go over everything (fheroes2 draws them last). NULL for no route. */
void comp_set_marks(const UWORD *marks);
/* The fog of war over the map (fog.h dir cache of the human player), NULL for none. Fogged
 * tiles get the fog clouds over everything. */
void comp_set_fog(const UWORD *fog_dir);
/* Tile (tx, ty) of the scene was rebuilt (scene_update_tile): recompose it and the tile below. */
void comp_tile_changed(LONG tx, LONG ty);
/* Compose (tx, ty) again the next time it is asked for. */
void comp_dirty(LONG tx, LONG ty);
/* The same for every tile (the fog's view changed: hot seat). */
void comp_dirty_all(void);

/* Tile (tx, ty) composed into the caller's c[8 * 32] (the composite layout) as the map shows it
 * but without the movers and the route marks, and without animation (the parts' first frames):
 * for the view world and the puzzle map. Only the rows set in rows are drawn (bit y: row y), the
 * others keep what c held. CP_FOG: with the fog (a tile fogged all over is black); skip: leave
 * out the parts it says yes to (the sprite id, the tile the part belongs to), may be NULL.
 * Outside the map: black. The composite cache is not touched. */
#define CP_FOG 1
void comp_plain(ULONG *c, LONG tx, LONG ty, ULONG rows, UWORD flags, BOOL (*skip)(UWORD id, LONG tx, LONG ty));

/* Copy the part of a composite at tile (tx, ty) that lies inside c into the ring. */
void ring_put_comp(Ring *r, LONG tx, LONG ty, const ULONG *comp, const RClip *c);

#endif
