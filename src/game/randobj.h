/* Random map objects resolved at map load, ported from fheroes2 (GPL-2.0-or-later):
 * World::LoadMapMP2 (info blocks: Castle::LoadFromMP2's race, Maps::UpdateCastleSprite,
 * Maps::ReplaceRandomCastleObjectId), World::ProcessNewMP2Map / updateTileMetadata /
 * setInitialObjectInfo (updateRandomArtifact, updateRandomResource, updateRandomMonster,
 * setMonsterOnTile, the invisible events) and World::setUltimateArtifact (sprite removal).
 *
 * randobj_resolve() changes the Map in place, as far as its data goes (parts, object types,
 * quantities), the way fheroes2 changes its tiles when it starts a new game on an original map:
 *
 *  - Random castles / towns get a race (the castle block's race byte; for "random", the owner's
 *    kingdom race if it has one, else a random race), their OBJNTWRD placeholder parts become
 *    the race's OBJNTOWN (castle or town variant by the block's "castle built" byte) and OBJNTWSH
 *    shadow parts, and their tiles become OBJ_CASTLE / OBJ_NON_ACTION_CASTLE.
 *  - Random monsters (all five kinds) become OBJ_MONSTER with a monster of the right level; the
 *    main part becomes MONS32 sprite <monster id> (0-based, PEASANT = 0), which is how fheroes2
 *    stores the monster on the tile. The renderer must draw OBJ_MONSTER tiles from MINIMON
 *    frames monster * 9 (+ idle frames monster * 9 + 1 + seq), not from MONS32, as fheroes2 does
 *    (MONS32 is the editor's icon; its "animated" flag is left as loaded).
 *  - Every OBJ_MONSTER tile (random or not) with quantity 0 gets fheroes2's random count
 *    (Monster::GetRNDSize): tile quantity = number of monsters, as fheroes2's metadata[0].
 *  - Random artifacts become OBJ_ARTIFACT with OBJNARTI sprite id * 2 - 1 (shadow on the left
 *    tile id * 2 - 2); random resources become OBJ_RESOURCE with OBJNRSRC sprite r * 2 + 1
 *    (shadow r * 2). The artifact / resource is read back from the sprite, as fheroes2 does for
 *    every artifact and resource tile (Artifact::getArtifactFromMapSpriteIndex,
 *    Resource::FromIndexSprite); quantities are left as loaded.
 *  - Events lose their (editor-only) main part, so they are not drawn.
 *  - The predefined Ultimate Artifact's parts (and its shadow on the left tile) are removed and
 *    the tile becomes OBJ_NONE; its position and radius are reported in RandObjInfo.
 *
 * Hero tiles are left alone (world.c places the heroes; pass_compute strips their markers).
 * Random choices use rnd.h, so the results differ from fheroes2's, but follow its rules
 * (levels, uniqueness of random artifacts while possible, the win-condition artifact never
 * chosen at random).
 *
 * pass_compute() gives the same passability on the resolved map as on the original one.
 * Call randobj_resolve() before pass_compute_ex(). */
#ifndef H2_RANDOBJ_H
#define H2_RANDOBJ_H

#include <stdint.h>

#include "../conv/mp2.h"

#define RANDOBJ_RACE_NONE 0xFF

typedef struct {
    /* Final race (0 knight, 1 barbarian, 2 sorceress, 3 warlock, 4 wizard, 5 necromancer) of the
     * castle in each Map.castles slot, as Castle::LoadFromMP2 sets it (for a non-random castle
     * too); RANDOBJ_RACE_NONE for unused slots and castles without a race. */
    uint8_t castle_race[72];
    /* The predefined Ultimate Artifact (OBJ_RANDOM_ULTIMATE_ARTIFACT): its tile (-1 if the map
     * has none) and the radius around it (its quantity) in which the game hides the artifact,
     * and the artifact chosen (Artifact::Rand(ART_ULTIMATE), fheroes2 id; 0 if none). Placing it
     * (World::setUltimateArtifact: a random suitable tile in the radius, or anywhere if the map
     * has none) needs the passability and is left to the game. */
    int ultimate_tile;
    uint16_t ultimate_radius;
    uint8_t ultimate_artifact;
    /* fheroes2 artifactGlobalStatus: bit 0 excluded from random (the win-condition artifact),
     * bit 1 already chosen at random. For further Artifact::Rand draws at load (treasure chests,
     * skeletons... TODO in their modules). */
    uint8_t art_status[104];
} RandObjInfo;

/* Resolve the random objects of a freshly loaded map (heroes not yet stripped: the Map as
 * mp2_load returns it). kingdom_race[colour]: the race each player plays (0..5; any other value:
 * none, e.g. no such player). pol: nonzero for a Price of Loyalty map (.MX2, fheroes2
 * GameVersion::PRICE_OF_LOYALTY), whose PoL artifacts can then be chosen at random. *seed is the
 * rnd.h state and is advanced. info may be NULL. */
void randobj_resolve_ex(Map *m, const uint8_t kingdom_race[6], int pol, uint32_t *seed, RandObjInfo *info);

/* randobj_resolve_ex(m, kingdom_race, 0, seed, NULL). */
void randobj_resolve(Map *m, const uint8_t kingdom_race[6], uint32_t *seed);

/* Artifact::Rand(level mask): a random valid artifact of the level, not excluded, preferring
 * ones not chosen before; marks it chosen. 0 if none. status: RandObjInfo.art_status. */
unsigned randobj_artifact(uint8_t status[104], unsigned level, int pol, uint32_t *seed);

/* Monster::Rand(level): level 0 any monster, 1..4 a monster of that random-unit level.
 * Monster::GetRNDSize: the random count of a stack without a set size. */
unsigned randobj_monster(unsigned level, uint32_t *seed);
unsigned randobj_monster_count(unsigned monster, uint32_t *seed);

#endif
