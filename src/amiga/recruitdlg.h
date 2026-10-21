/* Dialog::RecruitMonster (dialog/dialog_recruit.cpp, GPL-2.0-or-later): the recruit window
 * (RECRBKG with the RECRUIT buttons), shared by the castle screen's dwellings (castlescreen.c,
 * which shows it as an overlay of its own) and the adventure map's dwellings (recruit_fs, on
 * the fscreen.h full screen over a picture of the map).
 *
 * The window is drawn into a REC_W x REC_H surface (its image REC_IX pixels in); sprites come
 * through the caller's bank cache (RecSprite: castlescreen.c's spr, or fs_sprite). */
#ifndef H2_RECRUITDLG_H
#define H2_RECRUITDLG_H

#include <exec/types.h>

#include "fscreen.h"

#define REC_W 352
#define REC_H 304
#define REC_X 144                              /* (640 - REC_W) / 2, a multiple of 8 */
#define REC_Y ((480 - REC_H) / 2 - 65)         /* fheroes2 windowOffsetY -65: the castle's bars stay visible */
#define REC_IX 16

typedef const SpriteRec *(*RecSprite)(const char *bank, unsigned index);

enum { REC_UP, REC_DOWN, REC_MAX, REC_OK, REC_CANCEL };

/* RedrawMonsterInfo + RedrawCurrentInfo: the window for count of monster mon (avail there),
 * the funds after the purchase from funds (RS_* order), button pressed (-1 none). */
void recruit_render(const FsSurf *s, RecSprite spr, unsigned mon, ULONG avail, ULONG count, const LONG *funds, int pressed);
/* Button b's rectangle in the window, and the button at window point (x, y) (-1 none). */
void recruit_button_rect(RecSprite spr, int b, WORD *x, WORD *y, WORD *w, WORD *h);
int recruit_button_at(RecSprite spr, WORD x, WORD y);
/* One input on the window (window coordinates): count changed within 0..max, *pressed follows
 * the mouse. Returns 1 for OK (count > 0), -1 for cancel, 0 otherwise. */
int recruit_input(RecSprite spr, int kind, UWORD code, WORD x, WORD y, ULONG *count, ULONG max, int *pressed);

/* The whole dialog on the fscreen screen that is open now (fs_comp shows what lies below):
 * how many of mon to buy, at most max (avail are there), funds the kingdom's; 0 if cancelled.
 * phase is given to the hook. */
ULONG recruit_fs(unsigned mon, ULONG avail, ULONG max, const LONG *funds, int phase);
/* The centre of button b on screen while recruit_fs runs (test scripts). */
void recruit_fs_pos(int b, WORD *x, WORD *y);

#endif
