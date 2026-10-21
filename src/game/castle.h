/* Castles and towns: what the map says about them and the building rules, ported from
 * fheroes2 (GPL-2.0-or-later): Castle::LoadFromMP2 / _postLoad / _setDefaultBuildings /
 * CheckBuyBuilding / GetActualDwelling / HasSeaAccess / setName / _joinRNDArmy
 * (castle/castle.cpp), AllCastles::AddCastle / Get (the castle footprint), the building costs
 * (castle/buildinginfo.cpp buildingStats), the building requirements and upgrades
 * (castle/castle_building_info.cpp) and ProfitConditions::FromBuilding (kingdom/profit.cpp).
 *
 * A castle's position is its centre, which is also its entrance tile and the position stored
 * in the MP2 castle list (fheroes2 Castle::GetCenter). fheroes2 registers a footprint of tiles
 * around it as "part of the castle" (castle_find); World::getCastleEntrance additionally wants
 * the tile's object type to be OBJ_CASTLE (castle_find_entrance).
 *
 * Built buildings and dwellings share one bit field with fheroes2's BuildingType bit values
 * (BUILD_* for buildings, DWELLING_* for the dwellings and their upgrades), as in fheroes2.
 * "Town or castle" is the BUILD_CASTLE bit (a town has BUILD_TENT instead), the captain is
 * BUILD_CAPTAIN, a map-forbidden castle is BUILD_CASTLE in `disabled`.
 *
 * Random numbers come from rnd.h; the draws have fheroes2's ranges but not its sequences. */
#ifndef H2_CASTLE_H
#define H2_CASTLE_H

#include <stdint.h>

#include "army.h"
#include "../conv/mp2.h"
#include "gamedefs.h" /* R_*, C_* */

/* fheroes2 BuildingType. */
#define BUILD_NOTHING      0x00000000u
#define BUILD_THIEVESGUILD 0x00000001u
#define BUILD_TAVERN       0x00000002u
#define BUILD_SHIPYARD     0x00000004u
#define BUILD_WELL         0x00000008u
#define BUILD_STATUE       0x00000010u
#define BUILD_LEFTTURRET   0x00000020u
#define BUILD_RIGHTTURRET  0x00000040u
#define BUILD_MARKETPLACE  0x00000080u
#define BUILD_WEL2         0x00000100u /* Farm, Garbage Heap, Crystal Garden, Waterfall, Orchard, Skull Pile */
#define BUILD_MOAT         0x00000200u
#define BUILD_SPEC         0x00000400u /* Fortifications, Coliseum, Rainbow, Dungeon, Library, Storm */
#define BUILD_CASTLE       0x00000800u
#define BUILD_CAPTAIN      0x00001000u
#define BUILD_SHRINE       0x00002000u /* necromancers, Price of Loyalty only */
#define BUILD_MAGEGUILD1   0x00004000u
#define BUILD_MAGEGUILD2   0x00008000u
#define BUILD_MAGEGUILD3   0x00010000u
#define BUILD_MAGEGUILD4   0x00020000u
#define BUILD_MAGEGUILD5   0x00040000u
#define BUILD_MAGEGUILD    0x0007C000u
#define BUILD_TENT         0x00080000u
#define DWELLING_MONSTER1  0x00100000u
#define DWELLING_MONSTER2  0x00200000u
#define DWELLING_MONSTER3  0x00400000u
#define DWELLING_MONSTER4  0x00800000u
#define DWELLING_MONSTER5  0x01000000u
#define DWELLING_MONSTER6  0x02000000u
#define DWELLING_MONSTERS  0x03F00000u
#define DWELLING_UPGRADE2  0x04000000u
#define DWELLING_UPGRADE3  0x08000000u
#define DWELLING_UPGRADE4  0x10000000u
#define DWELLING_UPGRADE5  0x20000000u
#define DWELLING_UPGRADE6  0x40000000u
#define DWELLING_UPGRADE7  0x80000000u /* Black Dragons */
#define DWELLING_UPGRADES  0xFC000000u

/* fheroes2 BuildingStatus. */
enum {
    BS_UNKNOWN_COND, BS_ALLOW_BUILD, BS_NOT_TODAY, BS_ALREADY_BUILT, BS_NEED_CASTLE, BS_BUILD_DISABLE,
    BS_SHIPYARD_NOT_ALLOWED, BS_UNKNOWN_UPGRADE, BS_REQUIRES_BUILD, BS_LACK_RESOURCES
};

/* Castle.flags (fheroes2 Castle modes, plus our own bookkeeping). */
#define CF_CUSTOM_ARMY 0x01 /* the map set the defenders */
#define CF_BUILD_TODAY 0x02 /* ALLOW_TO_BUILD_TODAY */
#define CF_SEA         0x04 /* HasSeaAccess (castle_set_sea_access) */
#define CF_POL         0x08 /* Price of Loyalty rules (the necromancer shrine) */
#define CF_PENDING     0x10 /* random faction: waiting for castle_set_race */

#define CASTLE_DWELLINGS 6

typedef struct {
    int16_t x, y;      /* centre = entrance tile */
    uint8_t color;     /* C_* owner, C_NONE neutral */
    uint8_t race;      /* R_*; R_RANDOM while CF_PENDING, R_NONE if the map gives no info block */
    uint8_t flags;     /* CF_* */
    uint32_t buildings; /* BUILD_* | DWELLING_* built */
    uint32_t disabled;  /* banned by the map: BUILD_CASTLE when a castle may not be built */
    uint32_t dwelling[CASTLE_DWELLINGS]; /* monsters waiting to be recruited, per level 1..6 */
    Army army;          /* garrison (custom defenders or neutral troops) */
    char name[14];
    uint8_t guild[16];  /* the mage guild's spells, built or not (mageguild.h layout); fixed at load */
} Castle;

/* MP2 castle info block size (MP2::MP2_CASTLE_STRUCTURE_SIZE). */
#define CASTLE_BLOCK_SIZE 70

/* Difficulty (fheroes2 Difficulty::DifficultyLevel). */
enum { DIFF_EASY, DIFF_NORMAL, DIFF_HARD, DIFF_EXPERT, DIFF_IMPOSSIBLE };

/* Castle(x, y, race): nothing built, neutral, no name. */
void castle_init(Castle *c, int x, int y, int race);

/* Castle::LoadFromMP2 + _postLoad for one 70-byte info block, on top of castle_init(x, y, race
 * of type_byte & 0x7F). Without custom buildings it gets the defaults: dwelling 1, and dwelling 2
 * with probability 75/50/25/10 % (easy/normal/hard/expert, 0 % impossible). A random faction
 * leaves race R_RANDOM and CF_PENDING: race-dependent loading waits for castle_set_race. Sea
 * access is not known here: castle_set_sea_access strips the shipyard (castles_load does).
 * pol: Price of Loyalty map (a necromancer tavern becomes a shrine). Returns 0, -1 if the block
 * is NULL (the castle then stays as castle_init left it, as fheroes2 does). */
int castle_load_mp2(Castle *c, const uint8_t *block, int x, int y, uint8_t type_byte, int difficulty,
                    int pol, uint32_t *seed);

/* The race a random-faction castle gets (LoadFromMP2): its owner's kingdom race if owned and
 * that is a real race, else a random one. kingdom_race: R_* of c->color's kingdom. */
int castle_random_race(const Castle *c, int kingdom_race, uint32_t *seed);

/* Set the race of a CF_PENDING castle and finish its loading (upgrades that do not exist for
 * the race, dwelling populations, neutral reinforcements, necromancer tavern). For a castle
 * that is not pending it only changes the race. */
void castle_set_race(Castle *c, int race, uint32_t *seed);

/* Castle::HasSeaAccess on the loaded map: one of the three tiles two rows below the centre is
 * water a boat can be put on. */
int castle_sea_access(const Map *m, int x, int y);
/* Record it; without sea access the shipyard is removed (_postLoad). */
void castle_set_sea_access(Castle *c, int has);

/* World::LoadMapMP2's castle part: one castle per m->castles entry (type 0x00-0x06 towns,
 * 0x80-0x86 castles; race from the low bits, 6 = random), each loaded from the info block
 * whose number is the quantity of the first tile (in index order) that has that number, an
 * object part on the OBJECT layer and an object type needing extended metadata; an OBJ_CASTLE
 * tile finds its castle with castle_find_entrance, OBJ_RANDOM_TOWN / OBJ_RANDOM_CASTLE with
 * castle_find. Then sea access, then names for the castles without one (castles_assign_names).
 * Random-faction castles stay CF_PENDING. Returns the number of castles (at most max). */
int castles_load(const Map *m, Castle *out, int max, int difficulty, int pol, uint32_t *seed);

/* updateCastleNames: each unnamed castle, in order, gets the first name of a shuffled copy of
 * the 72 default names that no castle uses yet. */
void castles_assign_names(Castle *cs, int n, uint32_t *seed);
const char *castle_default_name(unsigned i); /* 0..71, NULL beyond */

/* AllCastles::Get: index of the castle whose footprint covers (x, y) -- rows -2..1 and columns
 * -2..2 around the centre except the tile below the entrance, plus (0, -3); an earlier castle
 * wins overlaps. -1 if none. */
int castle_find(const Castle *cs, int n, int x, int y);
/* World::getCastleEntrance: castle_find, but only if tile_type (the tile's main object type) is
 * OBJ_CASTLE. */
int castle_find_entrance(const Castle *cs, int n, unsigned tile_type, int x, int y);

static inline int castle_is_castle(const Castle *c) { return (c->buildings & BUILD_CASTLE) != 0; }
static inline int castle_is_built(const Castle *c, uint32_t b) { return (c->buildings & b) != 0; }
static inline int castle_has_captain(const Castle *c) { return (c->buildings & BUILD_CAPTAIN) != 0; }
static inline int castle_may_build_castle(const Castle *c) { return !(c->disabled & BUILD_CASTLE); }
int castle_mage_guild_level(const Castle *c); /* 0..5 */
/* Castle::CountBuildings (the strength of the castle's towers in a siege). */
unsigned castle_count_buildings(const Castle *c);
/* Castle::GetMoraleModificator / GetLuckModificator / GetPowerModificator: what the castle
 * gives its defenders (a hero inside, the captain, the garrison): Tavern +1 and Barbarian
 * Coliseum +2 morale, Sorceress Rainbow +2 luck, Necromancer Storm +2 spell power. */
int castle_morale_bonus(const Castle *c);
int castle_luck_bonus(const Castle *c);
int castle_power_bonus(const Castle *c);

/* Dwelling helpers. level: 0..5. */
int castle_dwelling_level(uint32_t dwelling); /* DWELLING_MONSTERk / UPGRADEk -> k - 1, -1 if not one */
uint32_t castle_actual_dwelling(const Castle *c, uint32_t dwelling); /* GetActualDwelling */
uint32_t castle_upgrade_building(const Castle *c, uint32_t building); /* GetUpgradeBuilding */
/* Monster::FromDwelling: the monster a race's dwelling (or upgrade) produces; MON_UNKNOWN if none. */
unsigned dwelling_monster(int race, uint32_t dwelling);
/* The monster of a castle's dwelling level as it is built now (0 if not built). */
unsigned castle_level_monster(const Castle *c, unsigned level);

/* BuildingInfo::GetCost: resources (kingdom.h RS_* order) of a building for a race; all zero
 * if the race cannot build it. */
void building_cost(uint32_t building, int race, int32_t out[7]);
/* fheroes2::getBuildingRequirement: the buildings that must stand first. */
uint32_t building_requirement(int race, uint32_t building);
/* ProfitConditions::FromBuilding: daily gold of BUILD_CASTLE (1000), BUILD_TENT / BUILD_STATUE
 * (250), a warlock BUILD_SPEC (dungeon, 500); 0 otherwise. */
int32_t building_profit(uint32_t building, int race);

/* Castle::CheckBuyBuilding with the kingdom's funds (RS_* order). */
int castle_check_build(const Castle *c, const int32_t funds[7], uint32_t building);

/* Castle::_joinRNDArmy: a random reinforcement from the castle's own dwellings, better as the
 * days pass (day: World::CountDay, 0 before the game starts). */
void castle_join_rnd_army(Castle *c, unsigned day, uint32_t *seed);

#endif
