/* The adventure map's own screens, ports of fheroes2 (GPL-2.0-or-later):
 *  - the view world (kingdom/view_world.cpp ViewWorld::ViewWorldWindow): the whole map small,
 *    with the markers of the View spells' modes (DrawObjectsIcons) and two zoom levels;
 *  - the puzzle (kingdom/puzzle.cpp Puzzle::ShowMapsDialog, ShowStandardDialog; the map around
 *    the Ultimate Artifact of Interface::GameArea::GenerateUltimateArtifactAreaSurface in the TAN
 *    palette, the pieces not yet uncovered over it);
 *  - the adventure options (dialog/dialog_adventure.cpp Dialog::AdventureOptions);
 *  - the Town Portal's choice of a town (Dialog::selectKingdomCastle).
 * Drawn with the adventure step's banks (src/conv/adventure.h: ADVBORD, VIEW*, LGNDXTRA, MISC*,
 * LETTER*, VWFLAG*, VIEWPUZL, PUZZLE, APANBKG, APANEL, tan.bin) and STONBACK, ROUTE, LOCATORS on
 * the fscreen.h full screen.
 *
 * The small map is made from the tile composer (mapcomp.h comp_plain): each tile composed for the
 * pixel rows it is sampled at and sampled at 3, 4, 6 or 12 pixels a tile, the scale at which the
 * whole map fits the 448 x 448 view (fheroes2's zoom levels are 4, 6, 12 and 32); the zoom
 * button doubles it (the view then follows clicks). The movers (heroes, monsters, boats) are not
 * drawn: the heroes are markers, as in fheroes2.
 *
 * What the caller must provide: the fscreen open (fs_open) and the map's scene loaded (a game
 * is on), comp_set_fog done for the player's fog. The screens draw the whole screen; the dialogs
 * (options, town list) go over what fs_back() holds (the caller's picture of the map). */
#ifndef H2_ADVSCREEN_H
#define H2_ADVSCREEN_H

#include <exec/types.h>

#include "../game/fog.h"
#include "../game/world.h"
#include "fscreen.h"

/* The hook's phases */
enum { AS_PHASE_WORLD = 50, AS_PHASE_PUZZLE, AS_PHASE_OPTIONS, AS_PHASE_PORTAL, AS_PHASE_DIALOG };

typedef struct {
    const char *dir;   /* the installed data */
    World *world;
    const Fog *fog;    /* the player's (may be NULL: no fog) */
    UBYTE colour;      /* whose view (fheroes2 Settings::CurrentColor) */
    /* out */
    ULONG render_us;   /* the last small map's drawing time */
    ULONG fast_used;
} AdvScreenCtx;

/* ViewWorld::ViewWorldWindow(colour, mode): mode VW_* (advspell.h). Until Exit / Esc. */
void viewworld_run(AdvScreenCtx *c, int mode);

/* Puzzle::ShowMapsDialog for the colour. Until Exit / Esc. */
void puzzle_run(AdvScreenCtx *c);

/* Dialog::AdventureOptions(enable_dig): AO_* */
enum { AO_CANCEL, AO_WORLD, AO_PUZZLE, AO_INFO, AO_DIG };
int advopts_run(AdvScreenCtx *c, BOOL enable_dig);

/* Dialog::selectKingdomCastle( kingdom, notOccupiedByHero = true, "Town Portal", "Select town to
 * port to." ): the castle index chosen, -1 if none (Cancel, Esc, no town). */
int townportal_run(AdvScreenCtx *c, int hero);

/* For test scripts: the centre of what can be clicked. */
enum {
    AP_WORLD_EXIT, AP_WORLD_ZOOM, AP_WORLD_MAP, /* arg: 0 the view's centre, 1..4 the quarters */
    AP_PUZZLE_EXIT,
    AP_OPTION,                                  /* arg: AO_* */
    AP_PORTAL_ROW, AP_PORTAL_OK, AP_PORTAL_CANCEL
};
BOOL advscreen_pos(int what, int arg, WORD *x, WORD *y);

#endif
