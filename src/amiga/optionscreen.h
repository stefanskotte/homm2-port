/* System Options, in the shape of the original game's dialog (SPANBKG with SPANEL's icons, the
 * Okay button SPANBTN; the battle icons of CSPANEL) on the fscreen.h full screen, with what
 * fheroes2's Dialog::SystemOptions / openAudioSettingsDialog (dialog/dialog_system_options.cpp,
 * dialog_audio.cpp, battle/battle_dialogs.cpp; GPL-2.0-or-later) set: music and effects volume,
 * hero, enemy and scroll speed, battles (manual / auto) and the battle grid, the music source,
 * and a slot that opens the Amiga settings below (settings.h [amiga]). A click on an option
 * takes its next value; a right-click explains it.
 *
 * The caller opens the screen and fills fs_back() with what lies behind the window (the map).
 * apply (may be NULL) is called after every change, so the caller can make it take effect at
 * once (the music volume while the dialog is open). Returns TRUE if anything changed; the
 * caller then writes the file (settings_save). The hook of fs_set_hook sees OPT_PHASE. */
#ifndef H2_OPTIONSCREEN_H
#define H2_OPTIONSCREEN_H

#include <exec/types.h>

#include "fscreen.h"

#define OPT_PHASE 21

BOOL options_system(void (*apply)(void));

/* For test scripts: the centre of option slot 0..8 (rows of three) or of the Okay button (9). */
BOOL options_pos(int what, WORD *x, WORD *y);

/* The Amiga settings (settings.h [amiga]: the FPS counter, the panel at the start, the music
 * source, the screen mode, the effects' chip RAM; the backlog's Amiga settings menu), a list in
 * the original game's save / load window, opened from System Options (its Amiga Settings slot)
 * and from the main menu (the door, T). The caller opens the screen; fs_back() is what lies
 * behind. apply as for options_system. TRUE if Okay kept a change (the caller writes the file);
 * Cancel takes the changes back. The hook sees OPT_AMIGA_PHASE. */
#define OPT_AMIGA_PHASE 22
BOOL options_amiga(void (*apply)(void));
/* For test scripts: the centre of entry row 0.. (as far as shown) or of Okay / Cancel. */
enum { OPT_AMIGA_OK = 100, OPT_AMIGA_CANCEL };
BOOL options_amiga_pos(int what, WORD *x, WORD *y);

#endif
