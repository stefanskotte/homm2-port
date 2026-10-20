/* The original right-hand panel shown with AGA sprites over a full-width map.
 *
 * Three attached sprite pairs (sprites 0-5), 64 hires pixels wide each, cover the panel for
 * the whole height; sprites 6 and 7 stay free (mouse pointer). Each horizontal band of the
 * panel has its own 15 colours, which the copper loads into palette entries 241..255 just
 * before the band starts. The sprites need the standard data fetch: the 64-pixel early fetch
 * used for fine horizontal scrolling takes the DMA slots of sprites 5-7, so with this panel
 * the map scrolls horizontally in 64-pixel steps (vertically it stays smooth). */
#ifndef H2_SPRPANEL_H
#define H2_SPRPANEL_H

#include <exec/types.h>

#include "display.h"

#define SPR_PANEL_X 448   /* screen x of the sprite image's left edge */
#define SPR_PANEL_SPRITES 6
#define SPR_BPLCON4 0x00FF /* both sprite colour banks at 240..255 */

BOOL sprpanel_load(const char *dir);
void sprpanel_free(void);
/* Sprite DMA data for sprite n (0-5) in field f (0 long/even lines, 1 short/odd lines). */
const UWORD *sprpanel_sprite(int n, int field);
UWORD sprpanel_bands(void);
UWORD sprpanel_band_line(int band); /* first screen line */
/* Copper MOVEs that load the band's colours (call after a WAIT). */
void sprpanel_band_colours(Cop *c, int band);

#endif
