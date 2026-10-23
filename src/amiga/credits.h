/* The credits, a port of fheroes2's Game::ShowCredits (game/game_credits.cpp; GPL-2.0-or-later)
 * on the fscreen.h full screen: a slideshow of pages, each faded in, held and faded out (the
 * palette faded: fs_fade), to the VICTORY music, until a key or a click. The pages are 640 x 443
 * battlefield backgrounds (CBKGLAVA, CBKGSWMP, CBKGWATR and CBKGGRAV darkened) with the texts and
 * the creatures of fheroes2's, below a header of 37 rows:
 *   this port (Heroes of Might and Magic II for the Amiga);
 *   the fheroes2 team (three pages);
 *   the Gold edition's community maps, when one of them is in the maps drawer;
 *   the Price of Loyalty team (three pages), when its data are installed;
 *   the Succession Wars team (two pages).
 * A sprite whose data are not installed is left out (an older installation has no CBKGGRAV:
 * those pages are then on black).
 *
 * The caller opens the screen first; the screen is black (fs_fade level 0) on return, and the
 * music is VICTORY's. The hook of fs_set_hook sees CR_PHASE_FADE while a page fades in or out
 * (and while the screen before fades out) and CR_PHASE_PAGE while a page is held. */
#ifndef H2_CREDITS_H
#define H2_CREDITS_H

#include <exec/types.h>

#include "fscreen.h"

enum { CR_PHASE_FADE = 70, CR_PHASE_PAGE };

/* dir: the installed data; maps_dir: the maps drawer; expansion: the Price of Loyalty's data
 * are installed. */
void credits_show(const char *dir, const char *maps_dir, BOOL expansion);

/* For test scripts: the page shown now (0 .. credits_pages() - 1; -1 before the first). */
int credits_page(void);
int credits_pages(void);

#endif
