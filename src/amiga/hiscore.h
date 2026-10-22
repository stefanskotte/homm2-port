/* The high scores, a port of fheroes2's Game::DisplayHighScores (game/game_highscores.cpp) and
 * HighScoreDataContainer (game/highscores.cpp; GPL-2.0-or-later) for the standard games, drawn
 * with the original art (HSBKG, HISCORE's title and buttons, the MINIMON creatures) on the
 * fscreen.h full screen: ten entries (player, scenario, days, rating) with the creature the
 * rating earns (gameover_score_monster; campaign_day_monster for the campaigns' list).
 *
 * The list is kept in a text file in the install drawer (PROGDIR:highscores.txt), one entry per
 * line "rating days player|scenario", best first; "#" lines are comments. Without the file the
 * list is fheroes2's defaults (Lord Kilburn .. Barock).
 *
 * The caller opens the screen first. The hook of fs_set_hook sees HS_PHASE. */
#ifndef H2_HISCORE_H
#define H2_HISCORE_H

#include <exec/types.h>

#include "fscreen.h"

#define HS_PHASE 22
#define HISCORE_FILE "PROGDIR:highscores.txt"

/* A game won, to enter: its map's name, the days it took, the score (gameover_score). */
typedef struct {
    char scenario[17];
    unsigned days, rating;
} HiscoreGame;

void hiscore_set_file(const char *path); /* NULL: HISCORE_FILE */

/* The screen until Exit (Esc). won: a game just won, NULL to only show the list. A won game
 * that ranks among the ten is entered: its row in yellow takes the player's name (typed in,
 * Return ends it; fheroes2 asks in a dialog) and the list is written back. A game that does
 * not rank returns at once, as fheroes2 does. */
void hiscore_show(const HiscoreGame *won);
/* The same for the campaigns' list (fheroes2 HIGHSCORES_CAMPAIGN): won->rating the campaign's
 * score (campaign_score: the days, with the difficulty), the fewer the better; scenario the
 * campaign's name. Its Standard button shows the other list (and the standard list's Campaign
 * button this one). The file keeps both, a campaign's lines start with "C ". */
void hiscore_show_campaign(const HiscoreGame *won);

#endif
