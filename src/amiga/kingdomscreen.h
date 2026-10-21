/* The kingdom overview, a port of fheroes2's Kingdom::openOverviewDialog (kingdom/
 * kingdom_overview.cpp, GPL-2.0-or-later) with the original art (OVERBACK, OVERVIEW, SCROLL,
 * ARTFX, MINISS; the portraits, castle icons and monsters of the asset banks) on the fscreen.h
 * full screen: the kingdom's heroes (portrait, primary and secondary skills, artifacts, army) or
 * its towns and castles (icon, visiting hero, name, garrison, the hero's army, the dwellings with
 * the creatures for hire and their growth), four rows at a time with a scroll bar; below them the
 * mines and the income, the funds, the gold per day, the day and the lighthouses.
 *
 * The caller opens the screen (fs_open) first; the overview draws all of it and returns when
 * it is closed (Exit, Esc or Return), or when a castle or hero icon was clicked: then the caller
 * opens that castle or hero and may come back (the list shown and its scroll position stay, as
 * fheroes2's _topCastleInKingdomView / KINGDOM_OVERVIEW_CASTLE_SELECTION do). The hook of
 * fs_set_hook sees KO_PHASE. */
#ifndef H2_KINGDOMSCREEN_H
#define H2_KINGDOMSCREEN_H

#include <exec/types.h>

#include "../game/world.h"
#include "fscreen.h"

#define KO_PHASE 20

enum { KO_CLOSED, KO_OPEN_CASTLE, KO_OPEN_HERO };

typedef struct {
    int what; /* KO_* */
    int arg;  /* the castle or hero (index into World.castles / heroes) */
} KoResult;

/* The overview of colour's kingdom. */
KoResult kingdom_overview(const World *w, int colour);
/* A fresh game: the heroes list, from the top (Kingdom::clear). */
void kingdom_overview_reset(void);

/* For test scripts: the centre of a button (0 heroes, 1 towns, 2 exit, 3 scroll up,
 * 4 scroll down), or of row 0..3's castle / hero icon (5 + row: the castle in the towns list,
 * the hero in the heroes list). */
BOOL kingdom_overview_pos(int what, WORD *x, WORD *y);

#endif
