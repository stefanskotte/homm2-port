/* The mouse pointer: a 3-colour 64-bit AGA sprite at full interlaced resolution, so each field
 * gets its own data holding that field's rows. PAL interlaced: sprite 4, because the early
 * fetch for fine scrolling leaves only sprites 0-4; its colours 249..251 are bank 15's pair 2
 * colours. DblPAL: the fetch leaves only sprites 0-2, so the pointer is sprites 0 and 1
 * attached (15 colours of the odd sprite's bank 15: 1..3 from sprite 0, 8 from sprite 1 under
 * the whole shape, the same 249..251). */
#ifndef H2_POINTER_H
#define H2_POINTER_H

#include <exec/types.h>

/* Loads pointer.bin and writes the pointer's colours into pal (256 x RGB8). */
BOOL pointer_load(const char *dir, UBYTE *pal);
void pointer_free(void);
/* Put the pointer's hot spot (its top left) at screen pixel (x, y). */
void pointer_move(WORD x, WORD y);
/* The wait cursor (the game's hourglass) instead of the arrow while on, where it moves; no
 * change if pointer.bin has none. */
void pointer_busy(BOOL on);
void pointer_idle(void); /* pointer_busy(FALSE) */
/* The data for sprite channel n in field f if the pointer uses that channel, else NULL. */
const UWORD *pointer_sprite(int n, int field);

#endif
