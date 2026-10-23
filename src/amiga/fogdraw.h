/* Fog of war over map composites (see mapcomp.h): the fog.bin cells of src/conv/banks.h,
 * chosen per tile by fog_tile_for (src/game/fogtile.h) from the tile's fog direction
 * (src/game/fog.h). Drawn last, after the route marks, as fheroes2 GameArea::Redraw does. */
#ifndef H2_FOGDRAW_H
#define H2_FOGDRAW_H

#include <exec/types.h>

/* fog.bin from dir into fast RAM, plus mirrored copies of the cloud-edge cells. */
BOOL fogdraw_load(const char *dir);
void fogdraw_free(void);
/* Fog cell index (fog_tile_for's result, 0..37) over comp (8 planes x 32 rows, plane p row y
 * at comp[p * 32 + y]), mirrored when flip: opaque fog pixels replace the tile's, shadow
 * pixels darken it (plane 7 set). Cells 0..3 (full fog) overwrite the whole composite, so
 * a tile whose fog direction is DIRECTION_ALL need not be composed at all. */
void fogdraw_tile(ULONG *comp, int index, int flip);
void fogdraw_tile_rows(ULONG *comp, int index, int flip, int y0, int y1); /* rows y0..y1 only */
/* The rows cell index changes (y0 == y1: none; -1: no fog, none). */
void fogdraw_rows(int index, int *y0, int *y1);
/* Full fog cell index (< 4) as a whole composite, NULL for other cells or none loaded. */
const ULONG *fogdraw_full(int index);

#endif
