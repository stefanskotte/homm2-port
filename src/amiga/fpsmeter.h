/* The FPS counter (settings.h SET_FPS, the Amiga settings): the frames drawn in the last second
 * and how many of them came late, two lines of the small font on a dark box in the top left
 * corner, as hardware sprite 1 over the display. Nothing of the picture is drawn over, so the
 * hardware scroller (scroll.c), the battle screen and the castle screen just add the sprite to
 * their copper lists.
 *
 * Colours: sprite 1 is an odd sprite, so BPLCON4's OSPRM picks its colour bank on its own; the
 * pointer (sprite 4, even: ESPRM) keeps bank 240. fps_init picks the bank among the palette's
 * 16 whose entries 1..3 hold the darkest and the brightest colour (the art's palette has no
 * spare entries there); the counter is drawn in those two.
 *
 * Cost: per frame fps_tick counts (a few instructions); once a second the text is drawn into the
 * sprite (fps_render_us tells how long that took). Chip RAM: 2 x 432 bytes. */
#ifndef H2_FPSMETER_H
#define H2_FPSMETER_H

#include <exec/types.h>

#include "display.h"

/* The sprite channel: 1 (0..4 survive the scroller's early fetch); DblPAL 2 (0..2 survive its
 * fetch, the pointer has 0 and 1). */
#define FPS_SPRITE (disp.fps_sprite)

/* After text_load: the sprite memory, the colours from pal (256 x RGB8). FALSE: no chip RAM. */
BOOL fps_init(const UBYTE *pal);
void fps_free(void);
void fps_enable(BOOL on); /* off: fps_sprite gives NULL */
BOOL fps_enabled(void);
/* One frame shown (late: it took more than its time); measures from the next second on after
 * fps_reset (a screen change, a dialog). */
void fps_tick(BOOL late);
void fps_reset(void);
/* The sprite data for interlace field 0 / 1, NULL when off: for the copper list's SPRxPT. */
const UWORD *fps_sprite(int field);
/* BPLCON4 for the copper list: the pointer's bank 240, the counter's bank for the other sprites
 * of its parity (odd; DblPAL even); 0x00FF when off, as before. */
UWORD fps_bplcon4(void);

/* For the tests: the last second's figures and the drawing time of the last update. */
UWORD fps_value(void);
UWORD fps_late(void);
ULONG fps_render_us(void);

#endif
