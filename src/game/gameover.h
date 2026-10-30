/* The end of the game: the map's victory and loss conditions, kingdoms that are vanquished, the
 * texts of the end and the score. Ported from fheroes2 (GPL-2.0-or-later): GameOver::Result::
 * checkGameOver, GetString, GetActualDescription and the DialogWins / DialogLoss texts
 * (game/game_over.cpp), World::KingdomIsWins / KingdomIsLoss / CheckKingdomWins /
 * CheckKingdomLoss / setHeroIdsForMapConditions (world/world.cpp, world_loadmap.cpp),
 * Kingdom::isLoss / LossPostActions and Kingdoms::GetNotLossColors / FindWins
 * (kingdom/kingdom.cpp), the conditions of Maps::FileInfo::readMP2Map / ConditionWins /
 * ConditionLoss / WinsCompAlsoWins with its alliances (FillUnions; maps/maps_fileinfo.cpp),
 * Game::GetRating / getGameOverScoreFactor (game/game.cpp) and the high score monsters of
 * HighScoreDataContainer::getMonsterByRating (game/highscores.cpp).
 *
 * The conditions come from the MP2 header (World.map.info): byte 29 the victory type (VIC_*
 * of mapinfo.h), 30 "the computer may win this way too", 31 "defeating everyone wins as well",
 * 32 u16 its first parameter, 34 the loss type (LOSS_*), 35 u16 its parameter, 44 u16 and
 * 46 u16 the second parameters (all little-endian). gameover_init (called by world_load)
 * reads them into World.cond with the heroes they name.
 *
 * When to check (fheroes2's places): after each action of a hero, after each player's turn
 * and at the beginning of each day, for the one human player (World.human). The caller shows
 * what gameover_check returns: first the vanquished computer players ("%{color} player has
 * been vanquished!"), then the defeat or victory, and ends the game. A hot seat game (several
 * human players, World.human the one whose turn it is) uses gameover_check_hot_seat instead,
 * the second half of checkGameOver: a human player who loses is out and the others play on.
 * Plain C, no Amiga calls.
 *
 * Alliances (World.cond.friends, set here; world_friends): WINS_SIDE and the computer ally of a
 * LOSS_HERO map. Allies share their fog (fog.h), do not fight or capture each other's mines,
 * cannot step on each other's heroes and castle entrances (path.c, aipath.c) and share some
 * kingdom visits (visit_set_allies). */
#ifndef H2_GAMEOVER_H
#define H2_GAMEOVER_H

#include <stddef.h>
#include <stdint.h>

#include "world.h"

/* GameOver:: conditions (the same bits as fheroes2). */
enum {
    GO_NONE = 0,
    GO_WINS_ALL = 0x01, GO_WINS_TOWN = 0x02, GO_WINS_HERO = 0x04, GO_WINS_ARTIFACT = 0x08, GO_WINS_SIDE = 0x10,
    GO_WINS_GOLD = 0x20,
    GO_WINS = 0x3F,
    GO_LOSS_ALL = 0x100, GO_LOSS_TOWN = 0x200, GO_LOSS_HERO = 0x400, GO_LOSS_TIME = 0x800,
    /* the human player lost because a computer player met the victory condition */
    GO_LOSS_ENEMY_WINS_TOWN = 0x10000, GO_LOSS_ENEMY_WINS_ARTIFACT = 0x20000, GO_LOSS_ENEMY_WINS_GOLD = 0x40000,
    GO_LOSS = 0x70F00
};

/* What the UI must redraw when a kingdom is lost (LossPostActions): its heroes leave the map,
 * its castles and captured objects lose their flags. Any member may be NULL. */
typedef struct {
    void (*tiles)(const int32_t *tiles, int n, void *user); /* map tiles whose parts changed */
    void (*hero_removed)(int hero, void *user);             /* world_remove_hero was done */
    void *user;
} GoHooks;

/* The hooks world_new_day uses when a kingdom is lost at the start of a day (banished after
 * seven days without a town); NULL (the default) for none. */
void gameover_set_hooks(const GoHooks *hk);
const GoHooks *gameover_hooks(void);

/* World.cond from the map header and the heroes on the map; World.cond.colors = the kingdoms in
 * the game. Called by world_load_setup once the heroes are placed; uses no random numbers. */
void gameover_init(World *w);
/* After a saved game is read: the kingdoms already vanquished are not announced again. */
void gameover_after_load(World *w);

/* Maps::FileInfo::ConditionWins / ConditionLoss: GO_* masks. */
uint32_t gameover_wins(const World *w);
uint32_t gameover_loss(const World *w);

/* The kingdom of colour c takes part in the game (a player of the map, not vanquished). */
int gameover_in_game(const World *w, int c);
/* Kingdom::isLoss: no castles and no heroes left. */
int gameover_kingdom_is_loss(const World *w, int c);
/* Kingdom::LossPostActions: out of the game, its heroes leave the map, its castles and
 * captured objects become neutral. Nothing if it is not in the game. hk may be NULL. */
void gameover_kingdom_lost(World *w, int c, const GoHooks *hk);

/* World::CheckKingdomWins / CheckKingdomLoss for colour c (meant for the human player). */
uint32_t gameover_kingdom_wins(const World *w, int c);
uint32_t gameover_kingdom_loss(const World *w, int c);

/* GameOver::Result::checkGameOver for a game with one human player (World.human): kingdoms
 * that are lost (Kingdom::isLoss) get LossPostActions first, as fheroes2 does the moment they
 * lose their last hero or castle. *vanquished (may be NULL) gets the computer players' colours
 * (bit per C_*) out of the game since the last check, to announce. Returns GO_NONE, a GO_LOSS_*
 * or a GO_WINS_* condition (loss before victory). */
uint32_t gameover_check(World *w, uint8_t *vanquished, const GoHooks *hk);
/* checkGameOver's multiplayer half (more than one human colour, world_hot_seat). current: the
 * colour whose turn it is (C_NONE between the days, a computer player during its turn). The
 * lost kingdoms go out as in gameover_check; vanquished gets the colours to announce (computer
 * players and human players other than current). cond: GO_NONE; the current human player's
 * victory (GO_WINS_*: the game ends, the dialog shown); its loss (GO_LOSS_*; LOSS_ALL alone
 * ends the game only when no human player is left, else that player is out and the turn
 * ends); or GO_LOSS_ALL when every human player is out. dialog: show DialogLoss / DialogWins
 * (fheroes2 shows the loss once, to a player still active at the call, not when banished). */
typedef struct {
    uint32_t cond;
    uint8_t vanquished;
    uint8_t end;    /* the game is over */
    uint8_t dialog; /* show the loss or victory dialog for World.human */
} GoCheck;
void gameover_check_hot_seat(World *w, int current, GoCheck *out, const GoHooks *hk);
/* fheroes2 does not show the defeat dialog when the human player was banished after the days
 * without a town (the "banished" message came at the end of the turn): 1 if it is to be shown. */
int gameover_show_loss_dialog(const World *w, uint32_t cond);

/* Texts, English (fheroes2's). out gets at most n bytes, NUL-terminated. */
const char *gameover_condition_name(uint32_t cond); /* GameOver::GetString */
/* GetActualDescription: the victory, then the loss condition of the map (two strings). */
void gameover_victory_text(const World *w, char *out, size_t n);
void gameover_defeat_text(const World *w, char *out, size_t n);
/* DialogWins / DialogLoss bodies; "" when fheroes2 shows no dialog (WINS_ALL). */
void gameover_win_message(const World *w, uint32_t cond, char *out, size_t n);
void gameover_loss_message(const World *w, uint32_t cond, char *out, size_t n);

/* The score: Game::GetRating (map and game difficulty, percent), getGameOverScoreFactor (from
 * the days played and the map size) and their product / 100. */
unsigned gameover_rating(const World *w);
unsigned gameover_score_factor(const World *w);
unsigned gameover_score(const World *w);
/* HighScoreDataContainer::getMonsterByRating: MON_* for a score. */
unsigned gameover_score_monster(unsigned score);
const char *gameover_score_monster_name(unsigned score); /* its name, for the rating text */

#endif
