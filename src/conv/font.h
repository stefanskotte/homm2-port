/* The game fonts as a bank for the engine's text drawing (src/amiga/text.c):
 *
 * font.bin  "H2FN", u16 version (1), u16 font count F (2), u16 colour count C (3),
 *           u16 shade count S (32);
 *           256 bytes  shadow table: palette index -> the index of that colour halved (what a
 *                      glyph's shadow pixel turns the background into);
 *           C x S bytes  colour tables: glyph pixel value -> palette index, for
 *                      UI_TEXT_WHITE, UI_TEXT_YELLOW, UI_TEXT_GREY (layout.h);
 *           F x 16 bytes font headers {u16 first char (0x20), u16 glyph count N,
 *                      u16 height (max oy + h), u16 line spacing, u16 space advance, u16 0,
 *                      u32 offset of the glyph records};
 *           per font N x 12-byte glyph records {u8 w, u8 h, s8 ox, s8 oy, u8 advance, u8 0,
 *                      u16 0, u32 offset of the pixels};
 *           pixels: w x h bytes per glyph, row-major: 0 clear, 1 shadow, 2 + k the font
 *                      shade k (the original palette index 10 + k, 0 <= k <= 26).
 *           Offsets are from the start of the file; all values big-endian.
 * Font 0 is SMALFONT.ICN, font 1 FONT.ICN, glyph i is character first + i. A glyph is
 * drawn at (pen x + ox, top + oy) and the pen moves on by advance (ox + w, as fheroes2
 * does); the space has no pixels. The original fonts are white (shades 10..36 of the
 * original palette); yellow and grey are fheroes2's palette remaps of them. */
#ifndef H2_FONT_H
#define H2_FONT_H
#include <stddef.h>
#include <stdint.h>

#include "agg.h"
#include "quant.h"

#define FONT_SHADES 32

/* Builds the bank in memory (caller frees) and, with outpath, writes font.bin.
 * reserved: palette entries at the top of each half the art must not use (see quant.h). */
uint8_t *font_build(Agg *const *aggs, int naggs, const Quant *q, int reserved, const char *(*outpath)(const char *name),
                    size_t *len);

/* Host renderer working from the bank, the same way the engine does: text s into an image
 * of palette indices (stride bytes per row), clipped to [cx0, cx1) x [cy0, cy1). */
int font_width(const uint8_t *bank, const char *s, int font);
void font_draw(const uint8_t *bank, uint8_t *idx, int stride, int cx0, int cy0, int cx1, int cy1, int x, int y,
               const char *s, int font, int colour);
/* s in the box (x, y, w, h): left-aligned or centred (UI_ALIGN_*), clipped to the box. */
void font_field(const uint8_t *bank, uint8_t *idx, int stride, int x, int y, int w, int h, const char *s, int font,
                int colour, int align);
#endif
