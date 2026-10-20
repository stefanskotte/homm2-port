/* The game's music tracks: fheroes2's MUS::MusicTrack ids (agg/mus.h, GPL-2.0-or-later), which
 * are the original CD's track numbers. data/music/tracks.txt (written by h2sound, edited by
 * the user) names a Protracker module for each by these names. Shared by the converter and
 * the engine. */
#ifndef H2_MUS_H
#define H2_MUS_H

#define MUS_LIST(X) \
    X(UNUSED) X(DATATRACK) X(BATTLE1) X(BATTLE2) X(BATTLE3) X(SORCERESS_CASTLE) \
    X(WARLOCK_CASTLE) X(NECROMANCER_CASTLE) X(KNIGHT_CASTLE) X(BARBARIAN_CASTLE) \
    X(WIZARD_CASTLE) X(LAVA) X(WASTELAND) X(DESERT) X(SNOW) X(SWAMP) X(OCEAN) X(DIRT) \
    X(GRASS) X(LOSTGAME) X(NEW_WEEK) X(NEW_MONTH) X(ARCHIBALD_CAMPAIGN_SCREEN) X(PUZZLE) \
    X(ROLAND_CAMPAIGN_SCREEN) X(CARAVANS) X(CARAVANS_2) X(CARAVANS_3) X(COMPUTER_TURN) \
    X(BATTLEWIN) X(BATTLELOSE) X(DUNGEON) X(WATERSPRING) X(ARABIAN) X(HILLFORT) \
    X(TREEHOUSE) X(DEMONCAVE) X(EXPERIENCE) X(SKILL) X(WATCHTOWER) X(XANADU) \
    X(ULTIMATE_ARTIFACT) X(MAINMENU) X(VICTORY)

enum {
#define MUS_ENUM(n) MUS_##n,
    MUS_LIST(MUS_ENUM)
#undef MUS_ENUM
    MUS_COUNT /* fheroes2 MUS::UNKNOWN */
};

/* The terrain themes (MUS::FromGround): a missing one falls back on GRASS. */
#define MUS_IS_TERRAIN(t) ((t) >= MUS_LAVA && (t) <= MUS_GRASS)

#endif
