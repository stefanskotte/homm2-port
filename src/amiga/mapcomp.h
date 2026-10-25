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

#include "assets.h"
#include "ring.h"

BOOL comp_init(void); /* after load_assets() */
void comp_free(void);
/* While a battle has the screen: the composites' stores freed (comp_park), then allocated
 * again (comp_unpark, FALSE if there is no memory for them; nothing if not parked). */
void comp_park(void);
BOOL comp_unpark(void);
/* The composite of map tile (tx, ty), composed on first use; a blank one outside the map. */
const ULONG *comp_get(LONG tx, LONG ty);
ULONG comp_composed(void); /* how many have been composed so far */
ULONG comp_prep_used(void); /* composites made ahead and still to come (statistics) */
/* Would comp_get(tx, ty) return the composite without composing it? */
BOOL comp_ready(LONG tx, LONG ty);
/* Is (tx, ty) under the fog all over (its picture the cloud, whatever its parts do)? */
BOOL comp_fogged(LONG tx, LONG ty);
/* Compose animated tile (tx, ty) for the next tick now (spare time), so that the tick only
 * copies it; FALSE if there was nothing to do (not animated, ready, or no room). */
BOOL comp_prepare(LONG tx, LONG ty);
BOOL comp_prepared(LONG tx, LONG ty); /* nothing for comp_prepare to do */
/* Make the mover-free layers of tile (tx, ty) now (spare time) if a mover can come there;
 * FALSE if there was nothing to do. */
BOOL comp_layer_build(LONG tx, LONG ty);
/* FALSE: tiles with movers near them are composed without making their layers (the same
 * picture; for filling the whole ring at once, the layers are made later in spare time). */
void comp_use_layers(BOOL on);
/* A mover's next state composed ahead (a walking hero's next frame, in the frame between two
 * steps): the caller has put that state into the movers for the call; tag says which mover.
 * When it comes, comp_take_step puts the prepared composite in (FALSE: none, the tile is
 * marked to be composed as comp_dirty does). Any change to the tile meanwhile drops it. */
BOOL comp_prepare_step(LONG tx, LONG ty, UWORD tag, UWORD ahead); /* ahead 1: for the next tick */
BOOL comp_take_step(LONG tx, LONG ty, UWORD tag);
/* The same, knowing that the change lies in box (map pixels): a composite made ahead from the
 * tile's current one for those rows only, and without one, those rows composed in place. */
BOOL comp_prepare_step_box(LONG tx, LONG ty, UWORD tag, UWORD ahead, const RClip *box);
BOOL comp_take_step_box(LONG tx, LONG ty, UWORD tag, const RClip *box);
/* Tile (tx, ty) changed only in box (map pixels): those rows composed again now if its composite
 * is current, else as comp_dirty. */
void comp_redo_box(LONG tx, LONG ty, const RClip *box);
void comp_set_tick(ULONG tick);
/* The map pixels of animated tile (tx, ty) its animation frames can change (empty: none);
 * FALSE: not known, all of it. */
BOOL comp_anim_box(LONG tx, LONG ty, RClip *box);
/* Does the tile change with the tick? (inline: the frame loops ask it for every tile in view) */
extern UBYTE *comp_anim_map;
static inline BOOL comp_animated(LONG tx, LONG ty)
{
    return tx >= 0 && ty >= 0 && tx < map_w && ty < map_h && comp_anim_map[ty * map_w + tx];
}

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
/* The tiles that look different when mover a becomes b on the same tile: those of the pieces
 * (body, flag, shadow) that changed, in both states; all of both when more than the pieces
 * changed. FALSE: nothing changed. */
BOOL comp_mover_changed_tiles(const Mover *a, const Mover *b, LONG *tx0, LONG *ty0, LONG *tx1, LONG *ty1);
/* Do a and b draw the same (every field equal; padding bytes left out)? */
BOOL comp_mover_same(const Mover *a, const Mover *b);
/* The map pixels where mover a's and b's pictures differ (the changed pieces of both, all of
 * both when more changed), x1/y1 exclusive; FALSE: nothing changed. */
BOOL comp_mover_changed_box(const Mover *a, const Mover *b, RClip *box);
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
/* The fog of (tx, ty) changed (it was old_dir): composed again only in the rows the old or new
 * fog overlay covers, when nothing else changed. */
void comp_fog_changed(LONG tx, LONG ty, UWORD old_dir);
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
/* The same within box too (map pixels, widened to whole 16-pixel words): for a tile whose
 * composite changed only there since it was put. */
void ring_put_comp_box(Ring *r, LONG tx, LONG ty, const ULONG *comp, const RClip *win, const RClip *box);
/* TRUE: ring_put_comp writes every longword without comparing with the mirror first (filling a
 * ring, where nearly all of them change); FALSE again after. */
void ring_put_all(BOOL on);
#ifdef RING_VERIFY
ULONG ring_check_comp(const Ring *r, LONG tx, LONG ty, const ULONG *comp, const RClip *c); /* words the ring differs in */
ULONG comp_check_full(LONG tx, LONG ty, const ULONG *c); /* longwords c differs from a full compose in */
#endif

#endif
