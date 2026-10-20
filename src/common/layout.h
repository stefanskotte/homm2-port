/* Screen layout shared by the converter (which draws the panels) and the engine (which
 * shows them and hit-tests the mouse). Coordinates are 640x480 screen pixels. */
#ifndef H2_LAYOUT_H
#define H2_LAYOUT_H

/* The full panel along the bottom and the mini strip that can replace it. */
#define UI_PANEL_Y 320
#define UI_MINI_Y 452

/* The little button that switches between them (SCROLL.ICN arrows, 14x14). */
#define UI_TOGGLE_W 14
#define UI_TOGGLE_H 14
#define UI_TOGGLE_X 622
#define UI_TOGGLE_PANEL_Y 2 /* within the panel: in its ornate top bar */
#define UI_TOGGLE_MINI_Y 7  /* within the mini strip */

/* Palette entries kept free of map art at the top of each half (base and shadow), for
 * sprite colours. The mouse pointer is sprite 4 with the sprite colour banks at 240, so it
 * uses entries 249..251. The sprite panel layout needs all 16. */
#define UI_RESERVED_COLOURS 8
#define UI_POINTER_SPRITE 4
#define UI_POINTER_COLOUR 249

/* ---- Dynamic text fields of the panels (font.bin; drawn by src/amiga/panelinfo.c). ----
 * The converter writes panel.bin and mini.bin without these texts; the engine keeps each
 * field's background and redraws the text in it. Coordinates are panel picture pixels:
 * x 0..639 (the planes start UI_PANEL_PLANE_X pixels further left), y from the panel's top.
 * A field is a box; its text's glyph tops sit on the box top, left-aligned or centred in
 * the box, and are clipped to it. Font metrics: small glyphs are 10 pixels tall (shadow
 * and descenders included), normal ones 16. */
#define UI_PANEL_PLANE_X 64  /* picture offset in the 704-pixel-wide panel planes */
#define UI_PANEL_PLANE_BPR 88 /* bytes per plane row */

#define UI_FONT_SMALL 0  /* SMALFONT.ICN */
#define UI_FONT_NORMAL 1 /* FONT.ICN */
#define UI_TEXT_WHITE 0
#define UI_TEXT_YELLOW 1
#define UI_TEXT_GREY 2
#define UI_ALIGN_LEFT 0
#define UI_ALIGN_CENTRE 1

/* F(id, x, y, w, h, font, colour, align). Positions follow fheroes2's status window
 * (interface_status.cpp) where the original has the field; the hero block is ours. */
#define UI_PANEL_FIELDS(F)                                                                    \
    F(PF_CASTLES, 504, 46, 36, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)             \
    F(PF_TOWNS, 556, 46, 36, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)               \
    F(PF_GOLD, 598, 46, 40, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)                \
    F(PF_WOOD, 500, 76, 22, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)                \
    F(PF_MERCURY, 522, 76, 22, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)             \
    F(PF_ORE, 545, 76, 22, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)                 \
    F(PF_SULFUR, 569, 76, 22, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)              \
    F(PF_CRYSTAL, 593, 76, 22, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)             \
    F(PF_GEMS, 615, 76, 22, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)                \
    F(PF_DATE, 338, 120, 140, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)              \
    F(PF_DAY, 338, 136, 140, 16, UI_FONT_NORMAL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)              \
    F(PF_HERO_NAME, 498, 94, 140, 10, UI_FONT_SMALL, UI_TEXT_YELLOW, UI_ALIGN_CENTRE)         \
    F(PF_HERO_INFO, 498, 110, 140, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)         \
    F(PF_HERO_MOVE, 498, 126, 70, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)          \
    F(PF_HERO_MANA, 568, 126, 70, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)          \
    F(PF_HERO_ARMY, 498, 142, 140, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE)

/* The mini strip: left-aligned rows at y 7 and 17, up to the buttons at x 462. */
#define UI_MINI_FIELDS(F)                                                                     \
    F(MF_HERO_NAME, 8, 7, 138, 10, UI_FONT_SMALL, UI_TEXT_YELLOW, UI_ALIGN_LEFT)              \
    F(MF_HERO_STATS, 8, 17, 138, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_LEFT)             \
    F(MF_GOLD, 150, 7, 136, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_LEFT)                  \
    F(MF_RESOURCES, 150, 17, 136, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_LEFT)            \
    F(MF_DATE, 290, 7, 168, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_LEFT)                  \
    F(MF_DAY, 290, 17, 168, 10, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_LEFT)

#define UI_FIELD_ID(id, x, y, w, h, font, colour, align) id,
enum { UI_PANEL_FIELDS(UI_FIELD_ID) UI_NUM_PANEL_FIELDS };
enum { UI_MINI_FIELDS(UI_FIELD_ID) UI_NUM_MINI_FIELDS };

#endif
