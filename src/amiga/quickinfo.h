/* The adventure map's right-click windows, drawn as fheroes2 draws them (GPL-2.0-or-later):
 * Interface::displayStandardPopupWindow (gui/ui_map_interface.cpp: QWIKINFO and the tile's text),
 * showQuickInfo( castle ) (QWIKTOWN: name, icon, flags, defenders) and showQuickInfo( hero )
 * (QWIKHERO: name and level, portrait, flags, luck and morale, the primary skills, spell and move
 * points, the army) of dialog/dialog_quickinfo.cpp, with Army::drawMultipleMonsterLines /
 * drawSingleDetailedMonsterLine and fheroes2::drawMiniMonsters (army/army.cpp,
 * army/army_ui_helper.cpp). The texts and what is shown come from src/game/qinfo.h.
 *
 * The windows are drawn by the CPU into a dialog.h Canvas (fast RAM) over what the caller put
 * there (the map below: the frames have shadows). Banks: BANK_QWIKINFO, BANK_QWIKHERO,
 * BANK_QWIKTOWN, BANK_MINILKMR (the objects step), LOCATORS, MINIPORT, FLAG32, MONS32. */
#ifndef H2_QUICKINFO_H
#define H2_QUICKINFO_H

#include <exec/types.h>

#include "../game/qinfo.h"
#include "../game/world.h"
#include "dialog.h"

/* The window's size for kind QI_* (0 x 0 if its bank is missing). */
void quickinfo_size(int kind, WORD *w, WORD *h);
/* Draw q's window with its top left at (x, y) of cv. viewer: whose view (Settings::CurrentColor). */
void quickinfo_draw(Canvas *cv, WORD x, WORD y, const World *w, uint8_t viewer, const QInfo *q);

#endif
