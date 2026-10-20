/* Builds the adventure-screen panels from the original interface art, for the Amiga layouts:
 *   panel.bin  the full panel along the bottom (640 x 160)
 *   mini.bin   the 28-pixel strip with the most used buttons
 *   pointer.bin   the mouse pointer as a 3-colour sprite (format at pointer_build in ui.c)
 *   sprpanel.bin  (optional) the original right-hand panel for AGA attached sprites
 * The first two are "H2PN", u16 width (704), u16 height, then 8 planes of width/8 x height bytes,
 * non-interleaved. The picture starts at x 64: the display fetches one 64-pixel block
 * ahead of the screen's left edge so the map above can scroll smoothly.
 * The radar shows the whole map. The hero, resource and date texts are not in the .bin
 * files: the engine draws them into the fields of layout.h (UI_PANEL_FIELDS,
 * UI_MINI_FIELDS) with font.bin (font.h), which ui_build also writes. The .ppm preview
 * written next to each shows sample texts drawn from that bank as the engine draws them.
 *
 * sprpanel.bin: "H2SR", u16 x (screen x of the image's left edge), u16 width, u16 height,
 * u16 band count, per band {u16 first screen line, 15 x RGB8 for colours 1..15}, then
 * width x height bytes of colour numbers 0..15 (0 transparent). Each band's 15 colours are
 * loaded into palette entries 241..255 by the copper; the map must leave the top
 * UI_SPRITE_COLOURS base entries (and so their shadows, 240..255) unused. */
#ifndef H2_UI_H
#define H2_UI_H
#include <stdint.h>

#include "agg.h"
#include "quant.h"

#define UI_SPRITE_COLOURS 16

/* fb/sh: the quantised whole-map render (palette indices and shadow flags), fw x fh. */
void ui_build(Agg *const *aggs, int naggs, const Quant *q, const uint8_t *fb, const uint8_t *sh, int fw, int fh,
              int sprite_panel, const char *(*outpath)(const char *name));
#endif
