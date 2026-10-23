/* The front end's screens and the in-game file dialogs, a port of fheroes2's
 * game/game_mainmenu.cpp (Game::MainMenu: the shingles, the lantern), game_newgame.cpp /
 * game_loadgame.cpp (the game type menu), game_scenarioinfo.cpp (ChooseNewMap: the game setup
 * with gui/player_info.cpp's opponents and classes, the difficulty, the rating),
 * dialog/dialog_selectscenario.cpp (the scenario list), dialog/dialog_selectfile.cpp (the save /
 * load list) and dialog/dialog_file.cpp (File Options), all GPL-2.0-or-later, drawn with the
 * original art these used (REDBACK + BTNNEWGM, NGHSBKG, REQSBKG, REQBKG, CPANBKG) on the
 * fscreen.h full screen. The rules (what a setup may choose) are src/game's (mapinfo.h).
 *
 * The caller opens the screen (fs_open), fills fs_back() with what lies behind the windows
 * (menu_background_main for the main menu picture, or a picture of the adventure map), runs
 * the screens below one after the other and closes it (fs_close). Every screen starts from
 * fs_back(). The hook of fs_set_hook sees the MS_PHASE_* phases. */
#ifndef H2_MENUSCREEN_H
#define H2_MENUSCREEN_H

#include <exec/types.h>

#include "../game/mapinfo.h"
#include "../game/world.h"
#include "fscreen.h"
#include "gamefiles.h"

enum {
    MS_PHASE_MAIN = 1,
    MS_PHASE_GAME_TYPE,
    MS_PHASE_SETUP,
    MS_PHASE_SCENARIOS,
    MS_PHASE_FILES,
    MS_PHASE_FILE_OPTIONS,
    MS_PHASE_DIALOG,
    MS_PHASE_MULTI,   /* the multi-player menu (Hot Seat, Network) */
    MS_PHASE_PLAYERS, /* the hot seat's number of players */
    MS_PHASE_CAMPAIGN_TYPE /* Original Campaign / Expansion Campaign */
};

/* HEROES.ICN with the shingles into fs_back() (fheroes2 drawMainMenuScreen). */
void menu_background_main(void);

/* The main menu (Game::MainMenu). MM_SETTINGS: the door on the left (fheroes2's settings
 * area) or T: the caller opens the Amiga settings (optionscreen.h) and the menu again.
 * MM_CREDITS: the caller shows the credits (credits.h) and the menu again, which fades the
 * screen back in. */
enum { MM_NEW_GAME, MM_LOAD_GAME, MM_QUIT, MM_SETTINGS, MM_CREDITS };
int menu_main(void);
/* New Game / Load Game: Standard, Campaign (below), Multi-Player (Game::NewMulti: Hot Seat,
 * then for a new game Game::SelectCountPlayers' 2..6 players; Network not available), Cancel.
 * 0: cancelled, 1: standard, n >= 2: hot seat with n players (a load: 2). */
int menu_game_type(BOOL load);
/* menu_game_type's Campaign Game (fheroes2 Game::NewGame / LoadCampaign): with the expansion's
 * campaign maps there the X_LOADCM choice comes first (Original / Expansion Campaign). A load
 * returns MENU_CAMPAIGN_ORIGINAL for the campaign saves. */
enum { MENU_CAMPAIGN_ORIGINAL = 100, MENU_CAMPAIGN_EXPANSION = 101 };
/* Which campaigns the maps drawer has (campaign.h campaign_sw_present / campaign_pol_present). */
void menu_set_campaigns(BOOL original, BOOL expansion);
/* The game setup for maps[*map] (in: the map shown first) for players human players (1: a
 * standard game; 2..6: hot seat, fheroes2's multiplayer setup: a click selects a player, a
 * click on another swaps them where the map allows); its Select button opens the scenario list
 * (the caller passes the maps the players can play: mapinfo_hot_seat_ok). TRUE: start the game
 * with *map and *setup (setup->humans set for hot seat). */
BOOL menu_setup(const MapListEntry *maps, int nmaps, int *map, int players, WorldSetup *setup);
/* The save (save TRUE) or load list. name: in the default name (save), out the stem chosen.
 * TRUE: chosen (a save over an existing name was confirmed). */
BOOL menu_select_file(const SaveListEntry *saves, int n, BOOL save, char *name, int size);
/* File Options (Dialog::FileOptions); the caller asks the questions that follow. */
enum { FO_NEW_GAME, FO_LOAD_GAME, FO_SAVE_GAME, FO_QUIT, FO_CANCEL };
int menu_file_options(void);
/* A message (DLG_OK) or question (DLG_YES_NO) over the screen: DLG_BUTTON_*. */
int menu_message(const char *title, const char *body, int buttons);

/* The setup's defaults for a map (fheroes2 Players::Init for one human player): the first
 * colour humans may play, the map's races, normal difficulty. */
void menu_setup_default(const MapInfo *mi, WorldSetup *setup);
/* fheroes2 Game::GetRating. */
unsigned menu_rating(const MapInfo *mi, unsigned difficulty);

/* For test scripts: the centre of what can be clicked on the screen open now. */
enum {
    MP_MAIN_BUTTON,   /* arg: MM_NEW_GAME, MM_LOAD_GAME, 2 high scores, 3 credits, 4 quit */
    MP_TYPE_BUTTON,   /* arg: 0 standard, 1 campaign, 2 multi-player, 3 cancel; in the multi-player
                       * menu 0 hot seat, 1 network, 2 cancel; in the players menu 0..4 for 2..6
                       * players, 5 cancel */
    MP_MAIN_SETTINGS, /* the door (the Amiga settings) */
    MP_SETUP_SELECT, MP_SETUP_OK, MP_SETUP_CANCEL,
    MP_SETUP_DIFFICULTY, /* arg: DIFF_* */
    MP_SETUP_OPPONENT,   /* arg: colour */
    MP_SETUP_CLASS,      /* arg: colour */
    MP_LIST_OK, MP_LIST_ROW, /* arg: row on screen */
    MP_FILE_OK, MP_FILE_CANCEL, MP_FILE_ROW,
    MP_FO_BUTTON         /* arg: FO_* */
};
BOOL menu_pos(int what, int arg, WORD *x, WORD *y);
/* The list's current entry: the scenario list's index into maps, the file list's into saves
 * (-1 none); the setup screen's map. */
int menu_current(void);
/* The file list's name field. */
const char *menu_file_name(void);

#endif
