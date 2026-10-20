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

#endif
