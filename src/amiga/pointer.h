/* The mouse pointer: a 3-colour 64-bit AGA sprite (UI_POINTER_SPRITE) at full interlaced
 * resolution, so each field gets its own data holding that field's rows. Sprite 4 is used
 * because the early fetch for fine scrolling leaves only sprites 0-4. */
#ifndef H2_POINTER_H
#define H2_POINTER_H

#include <exec/types.h>

/* Loads pointer.bin and writes the pointer's colours into pal (256 x RGB8). */
BOOL pointer_load(const char *dir, UBYTE *pal);
void pointer_free(void);
/* Put the pointer's hot spot (its top left) at screen pixel (x, y). */
void pointer_move(WORD x, WORD y);
const UWORD *pointer_sprite(int field);

#endif
