/* The front end's graphics banks (h2conv -step menu): the main menu, the new game and load
 * game menus, the scenario list, the game setup screen and the file dialogs, as fheroes2 draws
 * them (game/game_mainmenu.cpp, game_newgame.cpp, game_scenarioinfo.cpp,
 * dialog/dialog_selectscenario.cpp, dialog_selectfile.cpp, dialog_file.cpp, with the original
 * art those used before the generated buttons).
 *
 * Writes <ICN>.obj (H2OB, banks.h) for HEROES (the 640x480 picture), BTNSHNGL (its shingle
 * buttons, 4 frames each), SHNGANIM (the lantern animation), REDBACK + BTNNEWGM (the new game
 * menu) with BTNMP and BTNHOTST (Multi-Player: Hot Seat, and its number of players), NGHSBKG + NGEXTRA (the game setup), REQSBKG + REQUESTS (the scenario list), REQBKG +
 * REQUEST + ESCROLL (the save / load lists), CPANBKG + CPANEL (the in-game file options),
 * OVERBACK + OVERVIEW + SCROLL + ARTFX + MINISS (the kingdom overview, kingdom/kingdom_overview.cpp),
 * SPANBKG + SPANEL + SPANBTN and CSPANBKG + CSPANEL + CSPANBTN (System Options and the battle
 * options, dialog/dialog_system_options.cpp, battle/battle_dialogs.cpp), HSBKG + HISCORE (the
 * high scores, game/game_highscores.cpp), CAMPBKGG / CAMPBKGE + CAMPXTRG / CAMPXTRE + CTRACK00..06
 * (the campaign scenario screens, game/game_campaign.cpp) and with HEROES2X.AGG X_CMPBKG + X_CMPEXT
 * + X_CMPBTN + X_TRACK1..4, X_IVY (the expansion's campaign choice) and X_LOADCM (Original /
 * Expansion Campaign), and menu.bin: "H2MN", u16 version 1, u8 flags (1: the Price of Loyalty archive was there, so its
 * .MX2 maps can be played). */
#ifndef H2_MENU_H
#define H2_MENU_H

#include "agg.h"
#include "quant.h"

void menu_write(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name));

/* The game's drawer (for X_IVY's palette, IVYPOL.SMK in DATA or ANIM). */
void menu_set_game_dir(const char *dir);

#endif
