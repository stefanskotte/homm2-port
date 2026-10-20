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

/* Copy the part of a composite at tile (tx, ty) that lies inside c into the ring. */
void ring_put_comp(Ring *r, LONG tx, LONG ty, const ULONG *comp, const RClip *c);

#endif
