/* The right-click information of the adventure map, ported from fheroes2 (GPL-2.0-or-later):
 * dialog/dialog_quickinfo.cpp (Dialog::QuickInfo for a tile, a castle, a hero: getQuickInfoText
 * and its show... helpers, the isFullInfo / isDetailedView rules), the dispatch of
 * Interface::AdventureMap::mouseCursorAreaPressRight (game/game_startgame.cpp), Army::SizeString /
 * TroopSizeString (army/army.cpp, the verbal estimates: fheroes2's default), Game::formatMonsterCount
 * and fheroes2::abbreviateNumber, Kingdom::IsTileVisibleFromCrystalBall, Kingdom::GetCountThievesGuild,
 * Maps::Tile::getIndexOfMainTile.
 *
 * The texts are decided here; the screens (the QWIKINFO, QWIKHERO, QWIKTOWN windows) are the
 * caller's. "viewer" is fheroes2's Settings::CurrentColor (the player looking), "focus" the hero
 * selected (Interface::GetFocusHeroes), -1 if none. The fog is the viewer's (NULL: none).
 *
 * As fheroes2 does, a right-click on a monster that a Crystal Ball sees puts it under the
 * viewer's Visions (advmap_vision_add): that is why the World is not const. Plain C99. */
#ifndef H2_QINFO_H
#define H2_QINFO_H

#include <stdint.h>

#include "fog.h"
#include "world.h"

#define QINFO_TEXT 160

enum { QI_TILE, QI_CASTLE, QI_HERO };

typedef struct {
    int kind;    /* QI_* */
    int index;   /* QI_CASTLE: the castle, QI_HERO: the hero */
    int tile;    /* the tile clicked */
    char text[QINFO_TEXT]; /* QI_TILE: the window's text, lines split by '\n' */
} QInfo;

/* mouseCursorAreaPressRight(tile): fog -> the tile's text ("Uncharted Territory"); a castle's
 * tiles -> QI_CASTLE (its text if no castle is found); a hero -> QI_HERO; else the tile's text. */
void qinfo_map(World *w, const Fog *fog, uint8_t viewer, int focus, int tile, QInfo *q);
/* Dialog::QuickInfo(tile): the text alone (the Dimension Door tile choice uses it too). */
void qinfo_tile_text(World *w, const Fog *fog, uint8_t viewer, int focus, int tile, char *out, int n);

/* showQuickInfo(hero)'s isFullInfo: neutral, allied, Identify Hero cast, or a Crystal Ball sees it. */
int qinfo_hero_full(const World *w, uint8_t viewer, int hero);
/* showQuickInfo(castle)'s isDetailedView: allied, or a Crystal Ball sees it. */
int qinfo_castle_detailed(const World *w, uint8_t viewer, int castle);
/* Kingdom::GetCountThievesGuild: the viewer's castles with a Thieves' Guild. */
unsigned qinfo_thieves_guilds(const World *w, uint8_t viewer);
/* Kingdom::IsTileVisibleFromCrystalBall */
int qinfo_crystal_ball(const World *w, uint8_t viewer, int tile);

/* drawMiniMonsters' count text: Game::formatMonsterCount(count, detailed, abbreviate) or, for a
 * garrison seen without detail, "???" with one Thieves' Guild and Army::SizeString with more. */
void qinfo_count_text(uint32_t count, int detailed, int abbreviate, int garrison, unsigned guilds, char *out, int n);
/* Army::SizeString: "Few", "Several", "Pack", "Lots", "Horde", "Throng", "Swarm", "Zounds", "Legion" */
const char *qinfo_size_string(uint32_t count);

/* Maps::Tile::getIndexOfMainTile: the main tile of the object on tile (itself for most), -1 if
 * a broken object has none. */
int qinfo_main_tile(const World *w, int tile);

#endif
