/* Per-object state on the adventure map that the MP2 file does not hold: fheroes2's tile
 * metadata[0..2] (Maps::Tile::metadata), the owner colour of captured objects (World
 * map_captureobj / CapturedObjects) and the visited-object lists of heroes and kingdoms
 * (Heroes::_visitedObjects, Kingdom::visit_object, Visit::LOCAL / GLOBAL). Ported from fheroes2
 * (GPL-2.0-or-later): Maps::setInitialObjectInfo / updateObjectInfoTile /
 * updateDwellingPopulationOnTile / updateMonstersOnTile / setMonsterOnTile (maps/
 * maps_tiles_helper.cpp, called from World::ProcessNewMP2Map's updateTileMetadata and from
 * World::NewWeek), Heroes::SetVisited / isVisited / isObjectTypeVisited (heroes/heroes.cpp),
 * Kingdom::SetVisited / isVisited (kingdom/kingdom.cpp) and MP2::isDayLife / isWeekLife /
 * isBattleLife (maps/mp2.cpp).
 *
 * Only tiles whose live object type (World.types) is an action object at load get an entry; the
 * entries are kept sorted by tile index. The state is attached to a World by tilestate_init and
 * found again with tilestate_of (a small registry, until World gets a field for it).
 *
 * Metadata meanings follow fheroes2 exactly per object type (see the getters in
 * maps_tiles_helper.cpp); the TS_* helpers below name the common ones. Resource types in
 * metadata are RS_* (kingdom.h) + 1, so that 0 means none (fheroes2 stores Resource bit values;
 * the order is the same). Artifacts are ART_*, spells fheroes2 Spell ids, skills SK_*. */
#ifndef H2_TILESTATE_H
#define H2_TILESTATE_H

#include <stddef.h>
#include <stdint.h>

#include "randtab.h"
#include "world.h"

#define TS_COLOR_UNUSED 6 /* fheroes2 PlayerColor::UNUSED: neutral grey (defeated dwelling guards) */

/* fheroes2 Maps::ArtifactCaptureCondition (metadata[2] of OBJ_ARTIFACT). */
enum {
    ACC_NONE = 0, ACC_PAY_2000_GOLD = 1, ACC_PAY_2500_GOLD_AND_3_RESOURCES = 2, ACC_PAY_3000_GOLD_AND_5_RESOURCES = 3,
    ACC_HAVE_WISDOM = 4, ACC_HAVE_LEADERSHIP = 5, ACC_FIGHT_50_ROGUES = 6, ACC_FIGHT_1_GENIE = 7, ACC_FIGHT_1_PALADIN = 8,
    ACC_FIGHT_1_CYCLOPS = 9, ACC_FIGHT_1_PHOENIX = 10, ACC_FIGHT_1_GREEN_DRAGON = 11, ACC_FIGHT_1_TITAN = 12,
    ACC_FIGHT_1_BONE_DRAGON = 13, ACC_CONTAINS_SPELL = 15
};
/* Monster::JOIN_CONDITION_* (metadata[2] of OBJ_MONSTER). */
enum { JOIN_SKIP = 0, JOIN_MONEY = 1, JOIN_FREE = 2 };

typedef struct {
    int32_t tile;
    uint16_t type;  /* the object type the entry was set up for (Tile::getMainObjectType(false)) */
    uint8_t color;  /* owner: C_*, C_NONE or TS_COLOR_UNUSED (map_captureobj colour) */
    uint8_t m2;     /* metadata[2] */
    uint32_t m0, m1; /* metadata[0], metadata[1] */
} TileMeta;

typedef struct {
    int32_t tile;  /* tile index, or a hero id for OBJ_HERO entries (unused yet) */
    uint16_t type; /* object type visited */
} Visit;

typedef struct {
    Visit *v;
    int n, cap;
} VisitList;

/* The adventure map state of advmap.h (boats, the puzzle, the Ultimate Artifact, mine guardians). */
#define ADV_BOATS 64      /* boats with an owner colour (the rest are neutral) */
#define ADV_GUARDS 64     /* mines with guardians */
#define PUZZLE_PIECES 48  /* numOfPuzzleTiles */
#define ULTIMATE_EDGE 9   /* ultimateArtifactOffset: no Ultimate Artifact this close to the edge */
#define ADV_VISION 64     /* monsters under the Visions spell per colour (fheroes2: no limit) */

/* Kingdom::modes kept here. */
enum { KM_IDENTIFYHERO = 0x02 };

typedef struct {
    int32_t tile;
    uint8_t color; /* C_* of Tile::_boatOwnerColor */
} AdvBoat;

typedef struct {
    int32_t tile;   /* the mine's action tile */
    uint8_t spell;  /* SPELL_HAUNT or SPELL_SET?GUARDIAN (Maps::getMineSpellIdFromTile) */
    uint16_t count; /* the guardians (the captured object's troop: monster by the spell) */
} AdvGuard;

typedef struct {
    uint8_t modes[6];                 /* KM_* by colour */
    uint8_t puzzle[6][PUZZLE_PIECES / 8]; /* by colour: piece i open = bit (i & 7) of byte i / 8 */
    int32_t ultimate_tile;            /* UltimateArtifact::_index, -1 if the map has none */
    uint8_t ultimate_art;             /* ART_* */
    uint8_t ultimate_found;
    int8_t ultimate_dx, ultimate_dy;  /* UltimateArtifact::_offset: the puzzle's centre from the tile */
    int nboats;
    AdvBoat boats[ADV_BOATS];
    int nguards;
    AdvGuard guards[ADV_GUARDS];
    /* Kingdom::_monstersUnderVision by colour: the monster tiles whose counts the player knows
     * (the Visions spell, a Crystal Ball's right-click), until the next day. */
    uint8_t nvision[6];
    int32_t vision[6][ADV_VISION];
} AdvState;

typedef struct TileState {
    int n;
    TileMeta *meta;                       /* sorted by tile */
    VisitList hero_visits[HERO_COUNT];    /* Visit::LOCAL, by hero id (HeroStats.id) */
    VisitList kingdom_visits[6];          /* Visit::GLOBAL, by colour */
    uint8_t art_status[RT_ARTIFACTS];       /* Artifact::Rand status, see randobj.h */
    uint8_t pol;                          /* Price of Loyalty map */
    AdvState adv;                         /* advmap.h */
    uint8_t nlight;                       /* the map's lighthouses (their tiles; they never come or go) */
    int32_t light[32];
} TileState;

/* Set up the object state of a freshly loaded World (after world_load): every action tile gets
 * its fheroes2 metadata (World::ProcessNewMP2Map -> updateTileMetadata -> setInitialObjectInfo),
 * castles their owner colour. Random draws use w->seed.
 *   pol: Price of Loyalty map (random artifacts may be PoL ones).
 *   art_status: RandObjInfo.art_status of the load (artifacts already chosen at random / the
 *     win-condition artifact), may be NULL: then the artifacts lying on the map count as chosen.
 *   mp2, len: the map file as loaded, may be NULL. Used for one fact the loaded Map no longer has:
 *     whether a monster stack's size was set by the map maker (fheroes2 setMonsterOnTile: such
 *     stacks only join for money); without it every stack counts as random-sized.
 * Returns the state (also registered for tilestate_of), NULL if out of memory. */
TileState *tilestate_init(World *w, int pol, const uint8_t *art_status, const uint8_t *mp2, size_t len);
TileState *tilestate_of(const World *w);
void tilestate_free(World *w);

/* The entry of a tile, NULL if it has none. */
TileMeta *tilestate_get(const World *w, int tile);

/* resetObjectMetadata */
static inline void tilemeta_reset(TileMeta *t)
{
    if (t)
        t->m0 = t->m1 = t->m2 = 0;
}

/* --- visits --- */

/* Heroes::SetVisited(tile, LOCAL / GLOBAL): marks the tile and every tile within 3 of it that
 * belongs to the same object (same live type and main part uid). type: the tile's object type. */
void visit_set(World *w, int hero, int tile, unsigned type, int global);
/* Heroes::setVisitedForAllies: the same (GLOBAL) for the hero's kingdom and its allies. */
void visit_set_allies(World *w, int hero, int tile, unsigned type);
/* Heroes::isVisited(tile, type) */
int visit_is(const World *w, int hero, int tile, unsigned type, int global);
/* Heroes::isObjectTypeVisited(type, type) */
int visit_type(const World *w, int hero, unsigned type, int global);
/* World::isAnyKingdomVisited */
int visit_any_kingdom(const World *w, int tile, unsigned type);
/* Heroes::ActionAfterBattle: the hero forgets the luck / morale objects (Visit::isBattleLife). */
void visit_after_battle(World *w, int hero);

/* --- new day / week (World::NewDay / NewWeek, Heroes / Kingdom ActionNewDay / ActionNewWeek) --- */

/* Visits with a one-day lifetime (the Magic Well) are forgotten. */
void tilestate_new_day(World *w);
/* week = the new week's number (CountWeek, 2 on day 8). Visits with a one-week lifetime are
 * forgotten; from week 2 on, the weekly objects get new contents (updateObjectInfoTile: windmills,
 * water wheels, magic gardens, dwelling populations) and wandering monsters grow
 * (updateMonstersOnTile, limit 4000). */
void tilestate_new_week(World *w, unsigned week);

/* --- helpers shared with action.c --- */

/* The map's info block of an object (signs, events, the Sphinx, jails...: MapTile.quantity), NULL
 * if it has none; *size its length. */
const uint8_t *tilestate_block(const World *w, int tile, unsigned *size);
/* The barrier colour (1 aqua .. 8 red, 0 none) of a Barrier or Traveller's Tent: fheroes2
 * getColorFromBarrierSprite / getColorFromTravellerTentSprite. */
unsigned tilestate_barrier_color(const World *w, int tile, unsigned type);

/* Info blocks (World::LoadMapMP2): a map event (byte 0 = 1; resources i32 x 7 from 1, artifact
 * u16 at 29, computer players 31, once only 32, colours 43..48, text from 49), a daily event
 * (byte 0 = 0, byte 42 = 1; computer players u16 at 31, first day 33, period 35), the Sphinx
 * (byte 0 = 0; resources, artifact, answers 31, 8 answers of 13 bytes from 32, the riddle from
 * 136). */
#define EVENT_BLOCK_MIN 50
#define SPHINX_BLOCK_MIN 137
#define SPHINX_RIDDLE 136

/* Artifact::Rand(level) with the state's status (0 if none). level: RT_ART_* bits (randtab.h). */
unsigned tilestate_rand_artifact(World *w, unsigned level);
/* Spell::getRandomSpell(level 1..5) */
unsigned tilestate_rand_spell(World *w, unsigned level);
/* Maps::getMonsterFromTile for dwellings, genie lamps, abandoned mines and OBJ_MONSTER. */
unsigned tilestate_monster(const World *w, int tile, unsigned type);

#endif
