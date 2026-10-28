/* Text and rectangles drawn by the CPU straight into 8 non-interleaved bitplanes (the panel
 * bitmaps), with the game fonts of font.bin (format: src/conv/font.h). Fonts and colours
 * are the layout.h UI_FONT_* and UI_TEXT_* numbers. Glyph shadow pixels darken what is
 * below them through the bank's shadow table, as the converter's preview does.
 * Coordinates are plane pixels (a panel picture's x + UI_PANEL_PLANE_X).
 * The RTG build (H2_RTG): plane[0] is a chunky surface (one byte per pixel) and bytes_per_row
 * its row length; the other planes are not used. */
#ifndef H2_TEXT_H
#define H2_TEXT_H

#include <exec/types.h>

#include "../common/layout.h"

typedef struct {
    WORD x0, y0, x1, y1; /* [x0, x1) x [y0, y1) */
} TextClip;

BOOL text_load(const char *dir); /* font.bin */
void text_free(void);

UWORD text_width(const char *s, int font);
UWORD text_height(int font); /* rows from the glyph top line to the lowest pixel */

/* s with its glyph tops on line y, starting at x; clipped to the planes' width. */
void text_draw(UBYTE *const plane[8], UWORD bytes_per_row, WORD x, WORD y, const char *s, int font, int colour);
/* The same, clipped to c. */
void text_draw_clip(UBYTE *const plane[8], UWORD bytes_per_row, const TextClip *c, WORD x, WORD y, const char *s,
                    int font, int colour);
/* s in the box (x, y, w, h), UI_ALIGN_LEFT or UI_ALIGN_CENTRE, clipped to the box. */
void text_draw_box(UBYTE *const plane[8], UWORD bytes_per_row, WORD x, WORD y, WORD w, WORD h, const char *s, int font,
                   int colour, int align);

void rect_fill(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, WORD w, WORD h, UBYTE colour);
/* w x h pixels from (sx, sy) of src to (dx, dy) of dst; fastest when sx and dx agree mod 8. */
void rect_copy(UBYTE *const dst[8], UWORD dbpr, WORD dx, WORD dy, UBYTE *const src[8], UWORD sbpr, WORD sx, WORD sy,
               WORD w, WORD h);

#endif
