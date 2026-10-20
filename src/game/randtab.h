/* Minimal monster / artifact / resource tables for resolving random map objects (randobj.c).
 * Ported from fheroes2 (GPL-2.0-or-later): monster/monster.cpp (Monster::GetRandomUnitLevel,
 * Monster::GetRNDSize), monster/monster_info.cpp (levels), resource/artifact.cpp
 * (Artifact::Level / LoyaltyLevel), resource/resource.cpp (Resource::GetIndexSprite).
 * Kept separate from the future monster / artifact modules on purpose; unify later.
 *
 * Monster ids here are 0-based in fheroes2 order (PEASANT = 0 .. WATER_ELEMENT = 65), which is
 * the MONS32 sprite index and fheroes2's Monster id - 1. Artifact ids are fheroes2's (1-based,
 * ULTIMATE_BOOK = 1 .. SPADE_NECROMANCY = 103), the OBJNARTI map sprite being id * 2 - 1 and its
 * shadow id * 2 - 2. */
#ifndef H2_RANDTAB_H
#define H2_RANDTAB_H

#include <stdint.h>

#define RT_MONSTERS 66   /* real monsters; MONS32 66..70 are the editor's random monsters */
#define RT_ARTIFACTS 104 /* artifact id range 0..103 (0 = unknown) */

/* Monsters of each random-unit level (Monster::GetRandomUnitLevel 1..4). */
extern const uint8_t randtab_mon_level[4][27];
extern const uint8_t randtab_mon_level_count[4];

/* Monster::GetRNDSize base value: the count of a wandering stack without a set size is
 * Rand(base / 2, base). */
extern const uint8_t randtab_mon_rnd_size[RT_MONSTERS];

/* Artifact::Level bits. */
enum {
    RT_ART_TREASURE = 0x01, RT_ART_MINOR = 0x02, RT_ART_MAJOR = 0x04, RT_ART_ALL_NORMAL = 0x07,
    RT_ART_ULTIMATE = 0x08, RT_ART_LOYALTY = 0x10, RT_ART_NORANDOM = 0x20
};
/* Per artifact id: its level. Price of Loyalty artifacts have RT_ART_LOYALTY plus the level they
 * have on a PoL map (LoyaltyLevel); on a Succession Wars map their level is RT_ART_LOYALTY only.
 * 0 for the ids that are not valid artifacts (0, 83 editor "any ultimate", 84..86 unused). */
extern const uint8_t randtab_art_level[RT_ARTIFACTS];

/* Artifact::Level for the map version. */
static inline unsigned randtab_artifact_level(unsigned id, int pol)
{
    unsigned l = id < RT_ARTIFACTS ? randtab_art_level[id] : 0;
    return ((l & RT_ART_LOYALTY) && !pol) ? RT_ART_LOYALTY : l;
}

/* Resources in fheroes2's Resource::Rand order (1..7): wood, mercury, ore, sulfur, crystal, gems,
 * gold. OBJNRSRC map sprite of resource r (0-based in that order) is r * 2 + 1, its shadow
 * (on the tile to the left) r * 2. */
#define RT_RESOURCES 7

#endif
